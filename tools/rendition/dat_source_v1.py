"""Identity and cache layout shared by player exports and world components."""

import hashlib
import os
import re
import secrets
import shutil
import stat
import tempfile
import time
from pathlib import Path

from tools.rendition import strict_json
from tools.rendition.activation_v1 import EDITOR_SOURCES_NAME
from tools.rendition.cookless_export_cache_v1 import (
    _hash_paths, _load_export_cache, _output_stats, _write_export_cache,
)


SOURCE_CACHE_DIRECTORY = "dat-sources"
# Shorter than SOURCE_CACHE_DIRECTORY, so an alternate fits the wizard's install path budget
# (wizard/InstallPathLimit.cs).
_ALTERNATE_CACHE_PREFIX = "dat-src-"
SOURCE_CACHE_KEY_FILE = "slot-key.txt"
SOURCE_CACHE_NAME_LENGTH = 32
# A slot that cannot be read and cannot be moved aside (a file still held open) is skipped for the
# next of these alternates, so Setup rebuilds the cache instead of failing (#8985).
SOURCE_CACHE_ALTERNATE_SLOTS = 2
# A set-aside slot keeps a name no longer than a slot's, so InstallPathLimit's bound still holds.
_SET_ASIDE_PREFIX = "unusable-"
EXPORT_CACHE_NAME = "export-cache-v1.json"
LOCAL_SOURCES_NAME = "sources.json"
_ITERATIONS = re.compile(r"([1-9][0-9]{0,9})-([1-9][0-9]{0,9})-(0|[1-9][0-9]{0,9})\Z")


def require_source_identity(value: object) -> str:
    match = _ITERATIONS.fullmatch(value) if isinstance(value, str) else None
    if not match or any(int(iteration) > 0xFFFF_FFFF for iteration in match.groups()):
        raise ValueError("world source identity must be portal-cell-language DAT iterations")
    return value


def require_slot_key(key: str) -> str:
    iterations, _, digest = key.rpartition("-")
    require_source_identity(iterations)
    strict_json.hex32(digest, "DAT input digest")
    return key


def file_stamps(paths) -> dict[str, dict[str, int | str]]:
    stamps = {}
    for path in paths:
        status = path.stat()
        stamps[path.name] = {"bytes": status.st_size, "mtime_ns": str(status.st_mtime_ns)}
    return stamps


def refresh_slot_stamps(local_root: Path, dat: Path, names) -> bool:
    """Refresh timestamps only when the prepared base still has the same bytes. Setup holds its lock."""
    index = local_root / LOCAL_SOURCES_NAME
    _reject_redirect(index)
    state = strict_json.loads(index.read_bytes())
    matching = []
    for slot in state["slots"]:
        try:
            if dat.samefile(slot["dat"]):
                matching.append(slot)
        except FileNotFoundError:
            continue
    source = next((slot for slot in reversed(matching) if slot["overlay"] is None), None)
    if source is None:
        return False
    key = require_slot_key(source["key"])
    paths = [dat / name for name in names]
    recorded = source["dat_files"]
    current = file_stamps(paths)
    if recorded == current:
        return True
    if recorded.keys() != current.keys() or any(
            recorded[name]["bytes"] != stamp["bytes"] for name, stamp in current.items()):
        return False
    if _hash_paths(paths, root=dat) != key.rsplit("-", 1)[1] or file_stamps(paths) != current:
        return False
    for slot in matching:
        if slot["dat_files"] == recorded:
            slot["dat_files"] = current
    strict_json.publish(index, state, label="Local DAT sources")
    return True


def register_slot(local_root: Path, source: dict, *, make_default: bool,
                  index_name: str = LOCAL_SOURCES_NAME) -> None:
    """Publish the lookup only after the source's Local activation committed. The editor's index
    (EDITOR_SOURCES_NAME) never has a default."""
    index = local_root / index_name
    _reject_redirect(index)
    try:
        state = strict_json.loads(index.read_bytes())
    except FileNotFoundError:
        state = {"default": None, "slots": []}

    def same_location(entry):
        return (os.path.normcase(entry["dat"]) == os.path.normcase(source["dat"])
                and os.path.normcase(entry["overlay"] or "") == os.path.normcase(source["overlay"] or ""))

    state["slots"] = [entry for entry in state["slots"] if not same_location(entry)] + [source]
    if index_name == EDITOR_SOURCES_NAME:
        state["default"] = None
    elif make_default or state["default"] is None:
        state["default"] = source["key"]
    strict_json.publish(index, state, label="Local DAT sources")


def _reject_redirect(path: Path) -> bool:
    """Whether ``path`` exists; a redirect is a ValueError and an unreadable path an OSError."""
    # lstat, not Path.is_junction (3.12+; #8692): any reparse point is a redirect.
    try:
        status = os.lstat(path)
    except (FileNotFoundError, NotADirectoryError):
        return False
    if stat.S_ISLNK(status.st_mode) or getattr(status, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
        raise ValueError(f"DAT source cache contains a redirected path: {path}")
    return True


def _copy_regular_children(directory, names):
    for name in names:
        _reject_redirect(Path(directory) / name)
    return ()


def _link_or_copy(source, destination):
    try:
        os.link(source, destination)
    except OSError:
        shutil.copy2(source, destination)


def _relocate_entries(entries, source: Path, staged: Path, target: Path) -> None:
    for entry in entries.values():
        if not isinstance(entry, dict) or not isinstance(entry.get("outputs"), list):
            continue
        for output in entry["outputs"]:
            if not isinstance(output, dict) or not isinstance(output.get("path"), str):
                continue
            path = Path(output["path"])
            if not path.is_relative_to(source):
                continue
            relative = path.relative_to(source)
            if not relative.parts or ".." in relative.parts:
                continue
            copied = staged / relative
            if _output_stats((copied,)) == [{**output, "path": str(copied)}]:
                output["path"] = str(target / relative)


def _cache_slot_name(key: str) -> str:
    # Hash the full logical key, including the DAT iterations. Keep Windows export
    # paths short while checking the full key before opening an existing slot.
    return hashlib.sha256(key.encode("ascii")).hexdigest()[:SOURCE_CACHE_NAME_LENGTH]


def _cache_slot_names(key: str):
    yield _cache_slot_name(key)
    for index in range(1, SOURCE_CACHE_ALTERNATE_SLOTS + 1):
        yield hashlib.sha256(f"{key}\n{index}".encode("ascii")).hexdigest()[:SOURCE_CACHE_NAME_LENGTH]


def _check_cache_slot(target: Path, key: str) -> None:
    """An unreadable slot is an OSError; a redirect or another source's slot a ValueError."""
    marker = target / SOURCE_CACHE_KEY_FILE
    _reject_redirect(target)
    _reject_redirect(marker)
    expected = f"{key}\n".encode("ascii")
    with marker.open("rb") as stream:
        recorded = stream.read(len(expected) + 1)
    if recorded != expected:
        raise ValueError(f"DAT source cache slot {target} belongs to a different source")
    # A readable key does not make the slot usable: an elevated run can leave the folders an export
    # writes into unwritable to this account (#9055). Probe them so prepare_cache rebuilds the slot.
    for name in ("", "AcAssets", "export-source", "local-work"):
        directory = target / name if name else target
        if _reject_redirect(directory):
            require_writable_directory(directory)
    cache_file = target / EXPORT_CACHE_NAME
    if _reject_redirect(cache_file):
        for attempt in range(3):
            try:
                os.close(os.open(cache_file, os.O_RDWR | getattr(os, "O_BINARY", 0)))
                break
            except PermissionError:
                # A scanner holding the file a moment is not a reason to rebuild the slot.
                if attempt == 2:
                    raise
                time.sleep(0.2)


def require_writable_directory(directory: Path) -> None:
    """OSError unless this account can create and remove a file in directory. One attempt: on Windows
    tempfile.mkstemp retries a denied folder thousands of times."""
    probe = Path(directory) / f".write-probe-{secrets.token_hex(8)}"
    os.close(os.open(probe, os.O_CREAT | os.O_EXCL | os.O_WRONLY))
    os.unlink(probe)


def new_unique_directory(parent: Path, prefix: str) -> Path:
    """A new folder named prefix plus a random suffix under parent, in one attempt (tempfile.mkdtemp
    retries a denied folder thousands of times on Windows)."""
    directory = Path(parent) / f"{prefix}{secrets.token_hex(8)}"
    directory.mkdir()
    return directory


def sweep_set_aside(directory: Path) -> None:
    """Retry deleting what set_aside moved out of the way in directory; whatever is still held stays
    for the next run."""
    try:
        leftovers = list(directory.glob(f"{_SET_ASIDE_PREFIX}*"))
    except OSError:
        return
    for leftover in leftovers:
        shutil.rmtree(leftover, ignore_errors=True)


def set_aside(target: Path) -> bool:
    """Move a cache entry this account cannot use out of the way (#8985) and delete what can be
    deleted. False when it cannot be moved, such as while another process holds a file in it."""
    aside = target.parent / f"{_SET_ASIDE_PREFIX}{secrets.token_hex(11)}"
    try:
        target.rename(aside)
    except OSError:
        return False
    shutil.rmtree(aside, ignore_errors=True)
    return True


def _usable_slots_directory(cache: Path) -> Path:
    """The folder every slot lives in. One this account cannot use is moved aside whole; one that
    cannot be moved either (a file in it still held) gives way to the next alternate name, so
    Setup continues with a cache miss (#9055). A redirect stays a ValueError."""
    for index in range(SOURCE_CACHE_ALTERNATE_SLOTS + 1):
        slots = cache / (SOURCE_CACHE_DIRECTORY if index == 0 else f"{_ALTERNATE_CACHE_PREFIX}{index}")
        try:
            if _reject_redirect(slots):
                require_writable_directory(slots)
            return slots
        except OSError as error:
            print(f"[cookless] DAT source cache {slots} cannot be used ({error}); rebuilding it",
                  flush=True)
            if set_aside(slots):
                return slots
    raise OSError(f"no DAT source cache folder under {cache} can be written or moved aside; "
                  "run Setup again without administrator")


def prepare_cache(cache: Path, key: str, *, adopt_legacy: bool, create: bool = True) -> Path:
    """Open or create a compact cache slot bound to the full logical source key. A slot that
    cannot be read is a cache miss: it is moved aside and rebuilt, or, when it cannot be moved
    (a file still held open), the next alternate slot is used (#8985)."""
    key = require_slot_key(key)
    slots = _usable_slots_directory(cache)
    sweep_set_aside(slots)
    for name in _cache_slot_names(key):
        target = slots / name
        try:
            if _reject_redirect(target):
                _check_cache_slot(target, key)
                return target
        except OSError as error:
            print(f"[cookless] DAT source cache slot {target} cannot be read ({error}); rebuilding it",
                  flush=True)
            if not set_aside(target):
                continue
        if not create:
            return target
        if (created := _create_slot(cache, slots, target, key, adopt_legacy=adopt_legacy)) is not None:
            return created
    raise OSError(f"no DAT source cache slot under {slots} can be read or replaced")


def _create_slot(cache: Path, slots: Path, target: Path, key: str, *, adopt_legacy: bool) -> Path | None:
    """The new slot, or None when another run created it first and it cannot be read."""
    slots.mkdir(parents=True, exist_ok=True)
    entries = _load_export_cache(cache / EXPORT_CACHE_NAME) if adopt_legacy and not any(slots.iterdir()) else {}
    with tempfile.TemporaryDirectory(prefix="slot-", dir=cache) as temporary:
        staged = Path(temporary) / "source"
        staged.mkdir()
        (staged / SOURCE_CACHE_KEY_FILE).write_bytes(f"{key}\n".encode("ascii"))
        if entries:
            try:
                for name in ("AcAssets", "export-source"):
                    source = cache / name
                    _reject_redirect(source)
                    if source.is_dir():
                        shutil.copytree(source, staged / name, copy_function=_link_or_copy,
                                        ignore=_copy_regular_children)
            except OSError as error:
                # Adopting the legacy cache only saves time; a file this account cannot read
                # starts the slot empty instead (#9055).
                print(f"[cookless] the legacy export cache cannot be adopted ({error}); starting empty",
                      flush=True)
                entries = {}
                for name in ("AcAssets", "export-source"):
                    shutil.rmtree(staged / name, ignore_errors=True)
        if entries:
            _relocate_entries(entries, cache, staged, target)
            _write_export_cache(staged / EXPORT_CACHE_NAME, entries)
        try:
            staged.rename(target)
        except OSError:
            if not target.is_dir():
                raise
            try:
                _check_cache_slot(target, key)
            except OSError as error:
                print(f"[cookless] DAT source cache slot {target} cannot be read ({error}); "
                      "trying the next slot", flush=True)
                return None
    return target

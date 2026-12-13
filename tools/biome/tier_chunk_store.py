"""A shared store of Base biome tier chunks, keyed by their inputs (issue #7956).

A chunk's key (tier_chunks_v1.chunk_key) hashes everything the chunk is built from, and the bake
is deterministic, so a chunk baked once on any machine serves every later bake with the same key.
The single-file tiers (town wear and the region tiers) are stored whole the same way, keyed by
tier_file_cache.
The store is a LAN directory, by default Y:\\AC\\TierCache, laid out as
`<TierDirectory>/<key[:2]>/<key><ext>` with a `<key><ext>.sha256` beside each chunk.

Every machine reads it. Only a machine with MATTEKAR_TIER_CACHE_WRITE=1 (in its environment or
its user environment) writes the chunks it builds, so a single machine (the build machine once it
exists) is the writer. MATTEKAR_TIER_CACHE names another store root, or `off` for none. A store
that cannot be reached is skipped with one warning: the bake builds what it cannot fetch, and a
failed write never fails a bake.
"""

from __future__ import annotations

import os
from pathlib import Path
import threading
import uuid

ROOT_VARIABLE = "MATTEKAR_TIER_CACHE"
WRITE_VARIABLE = "MATTEKAR_TIER_CACHE_WRITE"
DEFAULT_ROOT = "Y:\\AC\\TierCache"
DIGEST_SUFFIX = ".sha256"


def _setting(name: str) -> str:
    """`name` from this process's environment, else (on Windows) the persistent user environment,
    which a process started before the variable was set never inherits."""
    value = os.environ.get(name)
    if value is not None or os.name != "nt":
        return (value or "").strip()
    import winreg
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, "Environment") as key:
            stored, kind = winreg.QueryValueEx(key, name)
    except OSError:
        return ""
    if kind == winreg.REG_EXPAND_SZ:
        stored = winreg.ExpandEnvironmentStrings(stored)
    return str(stored).strip()


class ChunkStore:
    """`root` is the store directory (None: no store); `writable` lets placed() publish."""

    def __init__(self, root: Path | None, writable: bool = False):
        self.root = Path(root) if root else None
        self.writable = writable and self.root is not None
        self.fetched = 0
        self.published = 0
        self._lock = threading.Lock()
        self._warned = False

    @classmethod
    def configured(cls) -> "ChunkStore":
        root = _setting(ROOT_VARIABLE) or (DEFAULT_ROOT if os.name == "nt" else "")
        if root.lower() == "off":
            root = ""
        return cls(Path(root) if root else None,
                   _setting(WRITE_VARIABLE).lower() in ("1", "true", "yes"))

    def describe(self) -> str:
        if self.root is None:
            return "no chunk store"
        return f"chunk store {self.root} ({'read and write' if self.writable else 'read only'})"

    def _paths(self, directory_name: str, key: str, suffix: str) -> tuple[Path, Path]:
        chunk = self.root / directory_name / key[:2] / f"{key}{suffix}"
        return chunk, chunk.with_name(chunk.name + DIGEST_SUFFIX)

    def _warn(self, action: str, error: OSError) -> None:
        with self._lock:
            if self._warned:
                return
            self._warned = True
        print(f"tier chunk store: cannot {action} {self.root} ({error}); the bake goes on without it",
              flush=True)

    def reuse(self, tier, fallback=None):
        """A tier_chunks_v1.write_chunks `reuse`: `fallback` first, then a chunk the store holds
        under this key whose copy has the recorded digest."""

        def reuse(name: str, key: str, destination: Path) -> bool:
            if fallback is not None and fallback(name, key, destination):
                return True
            if self.root is None or self._warned:
                return False
            if not self._fetch(tier.DIRECTORY_NAME, key, Path(name).suffix, destination):
                return False
            with self._lock:
                self.fetched += 1
            return True
        return reuse

    def placed(self, tier, then=None):
        """A tier_chunks_v1.write_chunks `placed`: `then` first, then (on the writer) the chunk is
        published unless the store already holds it intact under its key; a damaged or partial
        entry is replaced."""

        def placed(name: str, key: str, path: Path) -> None:
            if then is not None:
                then(name, key, path)
            if not self.writable or self._warned:
                return
            if not self._publish(tier.DIRECTORY_NAME, key, path):
                return
            with self._lock:
                self.published += 1
        return placed

    def _fetch(self, directory_name: str, key: str, suffix: str, destination: Path) -> bool:
        """Copy the entry under `key` to `destination` when its copy has the recorded digest; a
        missing, partial or damaged entry leaves no file there and returns False."""
        from tools.rendition import tier_files_v1

        chunk, digest = self._paths(directory_name, key, suffix)
        try:
            # A damaged digest only fails to match: the chunk is built.
            expected = digest.read_bytes().decode("ascii", "replace").strip()
        except FileNotFoundError:
            return False
        except OSError as error:
            self._warn("read", error)
            return False
        try:
            tier_files_v1.copy_replacing(chunk, destination)
        except FileNotFoundError:
            return False
        except OSError as error:
            self._warn("read", error)
            return False
        if tier_files_v1.sha256(destination).hex() != expected:
            destination.unlink()
            return False
        return True

    def _publish(self, directory_name: str, key: str, path: Path) -> bool:
        """Publish `path` under `key` unless the store already holds it intact; a damaged or
        partial entry is replaced. False when the store could not be written (warned once)."""
        from tools.rendition import tier_files_v1

        chunk, digest = self._paths(directory_name, key, Path(path).suffix)
        expected = tier_files_v1.sha256(path).hex()
        try:
            if (digest.is_file() and chunk.is_file()
                    and digest.read_bytes().decode("ascii", "replace").strip() == expected
                    and tier_files_v1.sha256(chunk).hex() == expected):
                return False
            chunk.parent.mkdir(parents=True, exist_ok=True)
            tier_files_v1.copy_replacing(path, chunk)
            # The digest last: a reader takes a chunk only once its digest is there and
            # matches, so a reader racing this write builds the chunk instead.
            temporary = digest.with_name(f".{digest.name}.{uuid.uuid4().hex}.tmp")
            try:
                temporary.write_text(expected + "\n", encoding="ascii")
                os.replace(temporary, digest)
            finally:
                temporary.unlink(missing_ok=True)
        except OSError as error:
            self._warn("write", error)
            return False
        return True

    def fetch_file(self, directory_name: str, key: str, target: Path, valid) -> bool:
        """A whole single-file tier (tier_file_cache): place the entry under `key` at `target`
        when its digest matches and `valid(path)` accepts it. The copy is checked beside
        `target` before it replaces it, so a rejected entry never touches the tier there."""
        if self.root is None or self._warned:
            return False
        target = Path(target)
        target.parent.mkdir(parents=True, exist_ok=True)
        candidate = target.with_name(f".{target.name}.{uuid.uuid4().hex}.fetch")
        try:
            if not self._fetch(directory_name, key, target.suffix, candidate):
                return False
            try:
                accepted = bool(valid(candidate))
            except (OSError, ValueError):
                accepted = False
            if not accepted:
                return False
            os.replace(candidate, target)
        except OSError as error:
            self._warn("read", error)
            return False
        finally:
            candidate.unlink(missing_ok=True)
        with self._lock:
            self.fetched += 1
        return True

    def publish_file(self, directory_name: str, key: str, path: Path) -> None:
        """On the writer, publish a whole single-file tier under `key`; never raises for the store."""
        if not self.writable or self._warned:
            return
        if self._publish(directory_name, key, Path(path)):
            with self._lock:
                self.published += 1

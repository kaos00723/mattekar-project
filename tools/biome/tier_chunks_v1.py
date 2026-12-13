"""Bake the chunks of a chunked world tier (compact coverage, family dressing) on one process pool.

Two things make a rebake cheap (issue #7822):

- Each chunk has a key: a digest of exactly what its blocks are built from -- the producer's
  version and recipe, the ground-cover fields, the block tasks the parent hands the workers
  (source blocks and their neighbours, keepouts, footprint masks) and the terrain control the
  workers read around the chunk. A chunk whose key matches one an earlier bake recorded is
  copied from that bake instead of rebuilt, so a DAT patch that touches a few landblocks
  rebuilds only the chunks that read them. The bake is deterministic, so a reused chunk is the
  same bytes a rebuild would write.
- Several chunks are in flight at once on the shared pool. One chunk at a time left the
  workers idle while the slowest blocks of each chunk finished and while the parent wrote the
  chunk file and measured its compressed size.

A killed bake keeps its finished chunks: `ChunkJournal` records each chunk's key and digest as
it lands, and the same bake run again keeps every chunk whose key and bytes still match
(issue #7799 for the world set; the Base tier bakes too, `resumable_tier`).
"""

from __future__ import annotations

import concurrent.futures
import hashlib
import os
import pickle
import shutil
import struct
import threading
from dataclasses import dataclass
from pathlib import Path
from typing import Callable

# How far, in landblocks, a worker reads terrain control past the block it builds: the road,
# water-bank and texel-context scans reach a few texels into the neighbouring blocks.
# test_biome_tier_chunks_v1 traces a bake to hold the producers to it.
CONTROL_REACH = 1
# Chunks built at once on the shared pool (see the module docstring).
CHUNKS_IN_FLIGHT = 3
KEY_DOMAIN = b"MattekarWorldTierChunkKeyV1\0"


@dataclass(frozen=True)
class Producer:
    """What tier_chunks needs from a chunked tier producer."""

    label: str
    tier: object  # the biome tier module (biome_coverage_tier_v1, biome_family_dressing_tier_v1)
    artifact_name: str
    worker_init: Callable
    build_region: Callable
    # (inputs, targets) -> (block tasks, failed footprint words); the tasks _build_region sends.
    region_tasks: Callable
    # inputs -> bytes naming the producer version, recipe and every whole-world input it reads.
    recipe: Callable


class _DigestWriter:
    def __init__(self, digest):
        self.write = digest.update


def reach(targets, distance: int) -> list[int]:
    """The in-world landblocks within `distance` (Chebyshev) of any target, ascending."""
    words = set()
    for word in targets:
        x, y = word >> 8, word & 0xFF
        for nx in range(max(0, x - distance), min(0xFE, x + distance) + 1):
            for ny in range(max(0, y - distance), min(0xFE, y + distance) + 1):
                words.add((nx << 8) | ny)
    return sorted(words)


def chunk_key(producer: Producer, inputs, targets) -> str:
    tasks, failed = producer.region_tasks(inputs, targets)
    digest = hashlib.sha256(KEY_DOMAIN)
    recipe = producer.recipe(inputs)
    digest.update(struct.pack("<I", len(recipe)) + recipe)
    # A failed footprint target still writes its surface frames from its source block.
    incomplete = [inputs.source.blocks[word] for word in sorted(failed)]
    pickle.Pickler(_DigestWriter(digest), protocol=5).dump((list(targets), tasks, incomplete))
    control = inputs.control
    view = memoryview(control.data)
    for word in reach(targets, CONTROL_REACH):
        entry = control.entries.get(word)
        if entry is None:
            digest.update(struct.pack("<HB", word, 0xFF))
            continue
        digest.update(struct.pack("<HB4sI", word, entry.kind, entry.uniform, entry.compressed_length))
        digest.update(view[entry.payload_offset:entry.payload_offset + entry.compressed_length])
    return digest.hexdigest()


class ChunkJournal:
    """The chunks a killed or failed bake finished, journalled as each lands. A chunk is kept
    only when its key matches this bake's and its file still has the recorded digest, so a
    changed input or a damaged file is rebuilt."""

    def __init__(self, journal: Path):
        self.journal = Path(journal)
        self.lock = threading.Lock()
        self.recorded: dict[tuple[str, str], tuple[str, str]] = {}
        if self.journal.is_file():
            data = self.journal.read_bytes()
            if not data.endswith(b"\n"):
                # A line cut short by a power loss is dropped, so its chunk is rebuilt and the
                # next record starts on a line of its own.
                data = data[:data.rfind(b"\n") + 1]
                with self.journal.open("r+b") as stream:
                    stream.truncate(len(data))
            for line in data.decode("ascii", errors="replace").splitlines():
                fields = line.split(" ")
                if len(fields) == 4 and all(len(value) == 64 for value in fields[2:]):
                    self.recorded[(fields[0], fields[1])] = (fields[2], fields[3])

    def reuse(self, tier, fallback=None):
        from tools.rendition import tier_files_v1

        def reuse(name: str, key: str, destination: Path) -> bool:
            recorded = self.recorded.get((tier.DIRECTORY_NAME, name))
            if (recorded is not None and recorded[0] == key and destination.is_file()
                    and tier_files_v1.sha256(destination).hex() == recorded[1]):
                return True
            return fallback is not None and fallback(name, key, destination)
        return reuse

    def placed(self, tier):
        from tools.rendition import tier_files_v1

        def placed(name: str, key: str, path: Path) -> None:
            entry = (key, tier_files_v1.sha256(path).hex())
            with self.lock:
                if self.recorded.get((tier.DIRECTORY_NAME, name)) == entry:
                    return
                self.recorded[(tier.DIRECTORY_NAME, name)] = entry
                self._append(f"{tier.DIRECTORY_NAME} {name} {entry[0]} {entry[1]}\n")
        return placed

    def _append(self, line: str) -> None:
        self.journal.parent.mkdir(parents=True, exist_ok=True)
        with self.journal.open("a", encoding="ascii", newline="\n") as stream:
            stream.write(line)
            stream.flush()
            os.fsync(stream.fileno())


def resumable_tier(write_tier, inputs, tier, tier_directory: Path, **options) -> dict[str, object]:
    """Bake a Base tier in place (`write_tier(inputs, tier_directory, reuse=, placed=, ...)`)
    resumably: the journal lives beside the tier directory, a run killed part way leaves its
    finished chunks there (the directory has no marker, so it never stages), and the next run
    keeps them. The journal goes once the marker is written.

    A chunk the journal lacks is fetched from the shared chunk store when it holds the key
    (tier_chunk_store), and on the store's writer every chunk built here is published to it."""
    from tools.biome import tier_chunk_store

    tier_directory = Path(tier_directory)
    journal = ChunkJournal(tier_directory.parent / f".{tier_directory.name}.chunk-journal.txt")
    if journal.recorded:
        print(f"[{tier.DIRECTORY_NAME}] resuming: {len(journal.recorded)} chunk(s) journalled by "
              "an earlier run", flush=True)
    store = tier_chunk_store.ChunkStore.configured()
    print(f"[{tier.DIRECTORY_NAME}] {store.describe()}", flush=True)
    summary = write_tier(inputs, tier_directory, reuse=journal.reuse(tier, store.reuse(tier)),
                         placed=store.placed(tier, journal.placed(tier)), **options)
    journal.journal.unlink(missing_ok=True)
    print(f"[{tier.DIRECTORY_NAME}] {summary.get('built_chunks', '?')} chunk(s) built, {store.fetched} fetched "
          f"from the chunk store, {store.published} published to it", flush=True)
    return summary


def prepare_directory(tier, tier_directory: Path, wanted: set[str]) -> None:
    """Clear an earlier bake's residue and marker and every chunk this bake will not write."""
    tier_directory.mkdir(parents=True, exist_ok=True)
    shutil.rmtree(tier_directory / ".chunk.tmp", ignore_errors=True)
    tier.sweep_temporaries(tier_directory)
    (tier_directory / tier.VERSION_MARKER_NAME).unlink(missing_ok=True)
    for name in tier.list_tier_files(tier_directory):
        if name not in wanted:
            (tier_directory / name).unlink()


def write_chunks(producer: Producer, inputs, tier_directory: Path, *, chunk_side: int,
                 pool_size: int, workers: int | None, reuse=None, placed=None):
    """Write every chunk of the world at `chunk_side` into `tier_directory` (not its marker).

    `reuse(name, key, destination)` may place an earlier bake's chunk with that key at
    `destination` and return True. `placed(name, key, path)` is told of every chunk once it is
    in the tier directory, built (on a driver thread) or reused, so a failed bake can resume
    from it. Returns (built reports by origin, keys by chunk name, the
    names reused)."""
    from tools.biome import compact_coverage_v1 as compact

    tier = producer.tier
    tier_directory = Path(tier_directory)
    origins = tier.world_chunk_origins(chunk_side)
    names = {origin: tier.chunk_file_name(origin, chunk_side) for origin in origins}
    prepare_directory(tier, tier_directory, set(names.values()))
    # The scratch directory lives BESIDE the tier, never inside it: the tier directory must
    # hold only chunk files and the marker.
    scratch = tier_directory.parent / f".{tier_directory.name}.bake.tmp"
    shutil.rmtree(scratch, ignore_errors=True)
    keys: dict[str, str] = {}
    reused: list[str] = []
    reports: dict[int, dict] = {}
    total = len(origins)

    def build(origin, executor):
        output = scratch / f"{origin:04X}"
        report = producer.build_region(inputs, output, origin_word=origin, side=chunk_side,
                                       workers=workers, write_report=False,
                                       pool=(executor, pool_size), tier_chunk=True)
        os.replace(output / producer.artifact_name, tier_directory / names[origin])
        shutil.rmtree(output, ignore_errors=True)
        # Here rather than when the parent collects the chunk: a failure elsewhere must not
        # forget a chunk that already landed.
        if placed is not None:
            placed(names[origin], keys[names[origin]], tier_directory / names[origin])
        return report

    def progress(origin, verb, report=None):
        detail = (f": {report['accepted_placements']:,} placements, {report['raw_bytes']:,} bytes"
                  if report else "")
        print(f"[{producer.label}] chunk {len(reports) + len(reused)}/{total} 0x{origin:04X} {verb}{detail}",
              flush=True)

    from tools.rendition import process_speed
    process_speed.run_at_full_speed()
    print(f"[{producer.label}] {total} chunks on {pool_size} workers, {process_speed.describe_speed()}", flush=True)
    try:
        with compact.block_pool(inputs, pool_size, producer.worker_init) as executor, \
                concurrent.futures.ThreadPoolExecutor(CHUNKS_IN_FLIGHT) as drivers:
            running: dict[concurrent.futures.Future, int] = {}

            def collect(block):
                if block:
                    done, _pending = concurrent.futures.wait(
                        running, return_when=concurrent.futures.FIRST_COMPLETED)
                else:
                    done = [future for future in running if future.done()]
                for future in done:
                    origin = running.pop(future)
                    reports[origin] = future.result()
                    progress(origin, "built", reports[origin])

            try:
                for origin in origins:
                    name = names[origin]
                    keys[name] = chunk_key(producer, inputs, compact.region_words(origin, chunk_side))
                    if reuse is not None and reuse(name, keys[name], tier_directory / name):
                        reused.append(name)
                        progress(origin, "reused")
                        if placed is not None:
                            placed(name, keys[name], tier_directory / name)
                        continue
                    # Keep at most a few chunks queued behind the running ones, so a failure
                    # stops the bake promptly and the keys stay ahead of the pool.
                    while len(running) >= CHUNKS_IN_FLIGHT * 2:
                        collect(True)
                    running[drivers.submit(build, origin, executor)] = origin
                    collect(False)
                while running:
                    collect(True)
            except BaseException:
                for future in running:
                    future.cancel()
                raise
    finally:
        shutil.rmtree(scratch, ignore_errors=True)
    return [reports[origin] for origin in origins if origin in reports], keys, reused

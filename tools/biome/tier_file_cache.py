"""Share the single-file Base tiers through the tier chunk store (issue #7956).

The chunked tiers (coverage, family dressing) share their chunks by tier_chunks_v1.chunk_key.
Town wear and the six region tiers (canyon, tundra, obsidian, wetland, desert coast, barren
mountains) are each one file, so each is stored whole, under a key that hashes:

- the producer: every repository Python module its entry modules import, followed through
  `tools.*` and relative imports at any depth (lazy imports inside functions included), with
  line endings normalized so a checkout's autocrlf setting does not change it;
- the biome data directory (tools/biome/data), which the producers read their regions,
  kits and fields from;
- the tier's own world inputs: its `source_identity` for a region tier, the bytes of every
  world input for town wear.

Third-party packages (numpy, Pillow) are not keyed, as tier_chunks_v1.chunk_key does not key
them. A fetched file replaces the tier only when its digest matches the store's record and the
tier's own validity check accepts it (the identity in its header, its checksum), so a damaged or
partial entry is rebaked. The store's rules hold: every machine reads, only the writer
publishes, and a store failure never fails a bake.
"""

from __future__ import annotations

import ast
import hashlib
from pathlib import Path
import struct

from tools.biome import tier_chunk_store

ROOT = Path(__file__).resolve().parents[2]
KEY_DOMAIN = b"MattekarWholeTierKeyV1\0"
PACKAGE = "tools"
DATA_DIRECTORY = Path("tools") / "biome" / "data"


def _module_file(root: Path, name: str) -> Path | None:
    parts = name.split(".")
    if parts[0] != PACKAGE:
        return None
    base = root.joinpath(*parts)
    for candidate in (base.with_suffix(".py"), base / "__init__.py"):
        if candidate.is_file():
            return candidate
    return None


def _imported(root: Path, name: str, path: Path) -> set[str]:
    """The module names `path` (module `name`) may import: each `import a.b`, `from a import b`
    as both `a` and `a.b`, and relative imports resolved against its package."""
    package = name if path.name == "__init__.py" else name.rpartition(".")[0]
    names = set()
    for node in ast.walk(ast.parse(path.read_bytes(), filename=str(path))):
        if isinstance(node, ast.Import):
            names.update(alias.name for alias in node.names)
        elif isinstance(node, ast.ImportFrom):
            if node.level:
                anchor = package.split(".")
                anchor = anchor[:len(anchor) - (node.level - 1)]
                base = ".".join(anchor + ([node.module] if node.module else []))
            else:
                base = node.module or ""
            names.add(base)
            names.update(f"{base}.{alias.name}" for alias in node.names)
    # Importing a.b.c runs every package __init__ on the way.
    for full in list(names):
        parts = full.split(".")
        names.update(".".join(parts[:index]) for index in range(1, len(parts)))
    return names


def producer_files(modules, root: Path = ROOT) -> list[Path]:
    """The repository source files `modules` import, transitively, sorted."""
    root = Path(root)
    seen: dict[str, Path] = {}
    pending = list(modules)
    while pending:
        name = pending.pop()
        if name in seen:
            continue
        path = _module_file(root, name)
        if path is None:
            continue
        seen[name] = path
        pending.extend(_imported(root, name, path) - seen.keys())
    return sorted(set(seen.values()))


def tier_key(modules, world: bytes, root: Path = ROOT) -> str:
    """The store key of a whole tier produced by `modules` from `world` (bytes naming every
    world input the bake reads, and any option that changes its output)."""
    root = Path(root)
    digest = hashlib.sha256(KEY_DOMAIN)
    data = root / DATA_DIRECTORY
    files = producer_files(modules, root)
    files += sorted(path for path in data.rglob("*") if path.is_file()) if data.is_dir() else []
    for path in files:
        relative = path.relative_to(root).as_posix().encode("utf-8")
        content = path.read_bytes().replace(b"\r\n", b"\n")
        digest.update(struct.pack("<I", len(relative)) + relative)
        digest.update(hashlib.sha256(content).digest())
    digest.update(struct.pack("<I", len(world)) + world)
    return digest.hexdigest()


class WholeTier:
    """One single-file tier's entry in the store: `fetch` before a bake, `publish` after it."""

    def __init__(self, directory_name: str, key: str, store: tier_chunk_store.ChunkStore | None = None):
        self.directory_name = directory_name
        self.key = key
        self.store = store if store is not None else tier_chunk_store.ChunkStore.configured()

    def fetch(self, target: Path, valid) -> bool:
        """Place the stored tier at `target` when it is intact and `valid(path)`; True on a hit."""
        if not self.store.fetch_file(self.directory_name, self.key, Path(target), valid):
            if self.store.root is not None:
                print(f"[{self.directory_name}] not in the {self.store.describe()}; baking", flush=True)
            return False
        print(f"[{self.directory_name}] fetched from the {self.store.describe()}", flush=True)
        return True

    def publish(self, path: Path) -> None:
        self.store.publish_file(self.directory_name, self.key, Path(path))
        if self.store.published:
            print(f"[{self.directory_name}] published to the {self.store.describe()}", flush=True)


def whole_tier(directory_name: str, modules, world: bytes, store=None) -> WholeTier:
    """The store entry of a tier produced by `modules` from `world` (see tier_key). A key that
    cannot be computed (an unreadable or unparsable source) only turns the store off."""
    store = store if store is not None else tier_chunk_store.ChunkStore.configured()
    if store.root is None:
        return WholeTier(directory_name, "", store)
    try:
        key = tier_key(modules, world)
    except (OSError, SyntaxError, ValueError) as error:
        print(f"[{directory_name}] cannot key the tier ({error}); baking without the chunk store",
              flush=True)
        return WholeTier(directory_name, "", tier_chunk_store.ChunkStore(None))
    return WholeTier(directory_name, key, store)


def region_tier(module: str, content_path: Path, identity: bytes, store=None) -> WholeTier:
    """The store entry of a region tier baked by `module` (its dotted name) into `content_path`
    (its CONTENT_PATH, whose directory names the store directory) from inputs with `identity`
    (the module's source_identity)."""
    return whole_tier(Path(content_path).parent.name, (module,), identity, store)

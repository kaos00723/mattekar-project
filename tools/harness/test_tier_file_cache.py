"""The single-file Base tiers through the shared tier chunk store (issue #7956): a reader fetches
what the writer baked, and a damaged entry, changed inputs or producer, or an unreachable store
only costs a bake."""

import io
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from tools.biome import obsidian_tier
from tools.biome import tier_chunk_store
from tools.biome import tier_file_cache
from tools.biome import town_wear
from tools.harness import test_town_wear
from tools.rendition import biome_town_wear_tier_v1 as town_wear_tier


class RegionTierTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.enterContext(patch("sys.stdout", new_callable=io.StringIO))
        sites = self.root / "landmarks.json"
        sites.write_text("{}", encoding="ascii")
        self.enterContext(patch.object(obsidian_tier, "SITES", sites))
        self.terrain = self.root / "terrain_world.bin"
        self.terrain.write_bytes(b"terrain")
        (self.root / "biome_scenery_footprints_v1.acbf").write_bytes(b"scenery")
        self.bake = self.enterContext(patch.object(obsidian_tier, "bake", return_value=b"baked body"))
        self.store_root = self.root / "store"

    def refresh(self, target, writable=False, store_root=None):
        store = tier_chunk_store.ChunkStore(store_root or self.store_root, writable)
        with patch.object(tier_chunk_store.ChunkStore, "configured", return_value=store):
            obsidian_tier.refresh(self.root, self.root / target)
        return (self.root / target).read_bytes()

    def entries(self):
        return sorted(path for path in self.store_root.rglob("*.acob"))

    def test_a_reader_fetches_the_writers_tier_and_rebakes_a_damaged_entry(self):
        written = self.refresh("writer/plains.acob", writable=True)
        self.assertEqual(self.bake.call_count, 1)
        (entry,) = self.entries()
        self.assertEqual(entry.parent.parent.name, obsidian_tier.CONTENT_PATH.parent.name)

        self.assertEqual(self.refresh("reader/plains.acob"), written)
        self.assertEqual(self.bake.call_count, 1)

        # A damaged copy, then an entry whose digest never landed: each is baked, not taken.
        entry.write_bytes(entry.read_bytes()[:-1])
        self.assertEqual(self.refresh("damaged/plains.acob"), written)
        Path(f"{entry}{tier_chunk_store.DIGEST_SUFFIX}").unlink()
        self.assertEqual(self.refresh("partial/plains.acob"), written)
        self.assertEqual(self.bake.call_count, 3)
        self.assertEqual(sorted(path.name for path in (self.root / "partial").iterdir()), ["plains.acob"])

    def test_changed_inputs_miss_the_store(self):
        self.refresh("writer/plains.acob", writable=True)
        self.terrain.write_bytes(b"patched terrain")
        self.refresh("reader/plains.acob")
        self.assertEqual(self.bake.call_count, 2)
        self.assertTrue(obsidian_tier.current(self.root / "reader/plains.acob",
                                              obsidian_tier.source_identity(self.root)))

    def test_an_unreachable_store_never_fails_the_bake(self):
        blocked = self.root / "not-a-directory"
        blocked.write_bytes(b"")
        written = self.refresh("writer/plains.acob", writable=True, store_root=blocked)
        self.assertTrue(obsidian_tier.current(self.root / "writer/plains.acob",
                                              obsidian_tier.source_identity(self.root)))
        self.assertTrue(written)


class ProducerKeyTests(unittest.TestCase):
    def test_the_key_follows_every_imported_module_and_ignores_line_endings(self):
        with tempfile.TemporaryDirectory() as name:
            root = Path(name)
            package = root / "tools" / "biome"
            package.mkdir(parents=True)
            (root / "tools" / "__init__.py").write_text("")
            (package / "__init__.py").write_text("")
            (package / "entry.py").write_text("def bake():\n    from tools.biome import helper\n")
            (package / "helper.py").write_text("from . import deep\n")
            (package / "deep.py").write_text("SCALE = 1\n")
            (package / "unrelated.py").write_text("SCALE = 1\n")

            def key():
                return tier_file_cache.tier_key(("tools.biome.entry",), b"world", root)

            first = key()
            (package / "unrelated.py").write_text("SCALE = 2\n")
            (package / "deep.py").write_bytes(b"SCALE = 1\r\n")
            self.assertEqual(key(), first)
            (package / "deep.py").write_text("SCALE = 2\n")
            self.assertNotEqual(key(), first)
            self.assertNotEqual(tier_file_cache.tier_key(("tools.biome.entry",), b"other", root), key())


class TownWearTests(unittest.TestCase):
    def test_a_reader_takes_the_writers_town_wear_chunk_and_writes_its_marker(self):
        with test_town_wear.world_fixture() as (root, world, _admission), \
                patch.object(town_wear, "town_words", return_value=(test_town_wear.WORD,)), \
                patch("sys.stdout", new_callable=io.StringIO):
            chunk = town_wear_tier.chunk_file_name(0x0000, 255)
            writer = tier_chunk_store.ChunkStore(root / "store", writable=True)
            town_wear.build_tier(root / "writer", world, workers=1, store=writer)
            with patch.object(town_wear, "generate", side_effect=AssertionError("baked")):
                town_wear.build_tier(root / "reader", world, workers=1,
                                     store=tier_chunk_store.ChunkStore(root / "store"))
            self.assertEqual((root / "reader" / chunk).read_bytes(), (root / "writer" / chunk).read_bytes())
            self.assertEqual(town_wear_tier.build_index(root / "reader").versions,
                             town_wear_tier.build_index(root / "writer").versions)

            # A changed world input is a different key: the reader bakes.
            world["control"].write_bytes(b"patched control")
            town_wear.build_tier(root / "changed", world, workers=1,
                                 store=tier_chunk_store.ChunkStore(root / "store"))
            self.assertFalse(town_wear.stale_inputs(root / "changed" / chunk, world))


if __name__ == "__main__":
    unittest.main()

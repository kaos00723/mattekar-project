"""The baked ambient-occlusion map (#8962): bake_many() bakes each level once, at half the roughness size."""
import json
from pathlib import Path
import tempfile
import unittest

from PIL import Image

from tools import payload_ao


class PayloadAoTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.bakes = []

    def payload(self, name, document, levels=('',), size=8):
        directory = self.root / name
        for level in levels:
            (directory / level).mkdir(parents=True, exist_ok=True)
            Image.new('L', (size, size), 90).save(directory / level / 'roughness.png')
            Image.new('L', (size, size), 30).save(directory / level / 'metallic.png')
        (directory / 'mesh.json').write_text(json.dumps(document), encoding='utf-8')
        return directory

    def fake_bake(self, value):
        def bake(jobs):
            for mesh, level, size, out in jobs:
                self.bakes.append((Path(mesh).parent.name, level, size))
                Image.new('L', (size, size), value).save(out)
            return [f'PAYLOAD_AO_BAKED {out}' for _, _, _, out in jobs]
        return bake

    def test_bakes_at_the_roughness_size_and_writes_half(self):
        creature = self.payload('creature', {'format': 'mattekar-authored-creature-pilot-1'})
        payload_ao.bake_one(creature, bake=self.fake_bake(200))
        ao = Image.open(creature / 'ao.png')
        self.assertEqual((ao.mode, ao.size, ao.getpixel((1, 1))), ('L', (4, 4), 200))
        self.assertEqual(self.bakes, [('creature', 0, 8)])
        self.assertEqual(Image.open(creature / 'roughness.png').getpixel((0, 0)), 90)

    def test_an_existing_map_is_kept_unless_rebaked(self):
        creature = self.payload('creature', {'format': 'mattekar-authored-creature-pilot-1'})
        payload_ao.bake_one(creature, bake=self.fake_bake(200))
        payload_ao.bake_one(creature, bake=self.fake_bake(10))
        self.assertEqual(Image.open(creature / 'ao.png').getpixel((0, 0)), 200)
        self.assertEqual(len(self.bakes), 1)
        payload_ao.bake_one(creature, rebake=True, bake=self.fake_bake(10))
        self.assertEqual(Image.open(creature / 'ao.png').getpixel((0, 0)), 10)

    def test_each_item_level_bakes_its_own_unwrap_in_one_batch(self):
        item = self.payload('item', {'format': 'mattekar-item-payload-1', 'lods': [{}, {}]}, levels=('', 'lod1'))
        creature = self.payload('creature', {'format': 'mattekar-authored-creature-pilot-1'})
        batches = []
        bake = self.fake_bake(220)
        found, _ = payload_ao.bake_many([item, creature], bake=lambda jobs: batches.append(len(jobs)) or bake(jobs))
        self.assertEqual(batches, [3])
        self.assertEqual(self.bakes, [('item', 0, 8), ('item', 1, 8), ('creature', 0, 8)])
        self.assertEqual(found, [item, item / 'lod1', creature])
        self.assertEqual(Image.open(item / 'lod1' / 'ao.png').getpixel((0, 0)), 220)


if __name__ == '__main__':
    unittest.main()

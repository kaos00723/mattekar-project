"""The live sandstone verifier's seed check against native placements (#8945)."""
import struct
import tempfile
import unittest
from pathlib import Path

from ue.Tools import sandstone_seed_check as seeds

SLAB, CAMPFIRE, CLUSTER = 0x020006CD, 0x01001080, 0x020004BF
BLOCK = 0x0DB9


def _f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def _acpl(blocks):
    """ACPL v2: {landblock: [(model, (x, y, z))]} in landblock-local metres."""
    header = struct.pack('<4sII', b'ACPL', 2, len(blocks))
    table, payload = b'', b''
    offset = len(header) + 14 * len(blocks)
    for word, records in blocks.items():
        table += struct.pack('<HIQ', word, len(records), offset + len(payload))
        for index, (model, position) in enumerate(records):
            payload += struct.pack('<II8f', index, model, *position, 1.0, 0.0, 0.0, 0.0, 1.0)
    return header + table + payload


def _acec(blocks):
    """ACEC v5 with one cell per landblock holding the given statics."""
    header = struct.pack('<4sII', b'ACEC', 5, len(blocks))
    table, payload = b'', b''
    offset = len(header) + 15 * len(blocks)
    for word, statics in blocks.items():
        table += struct.pack('<HIQB', word, 1, offset + len(payload), 0)
        payload += struct.pack('<HI7fHHB', 0x0100, 0x0D000001, 0, 0, -6, 1, 0, 0, 0, len(statics), 1, 0)
        for index, (model, position) in enumerate(statics):
            payload += struct.pack('<II8f', index, model, *position, 1.0, 0.0, 0.0, 0.0, 1.0)
        payload += struct.pack('<H', 0x0101) + struct.pack('<H', 1) + struct.pack('<I', 0x08000001)
    return header + table + payload


class SandstoneSeedCheckTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        # A slab, and a campfire stone whose native height is 0.005 m: half a centimetre in
        # float32 rounds to zero, while its presentation renders a hair higher.
        self.slab_local = (40.0, 60.0, 12.0)
        self.campfire_local = (10.0, 20.0, 0.005)
        self.cell_local = (30.0, 30.0, -5.2)
        (self.root / 'landblock_objects.bin').write_bytes(_acpl({BLOCK: [
            (CAMPFIRE, self.campfire_local), (0x02000001, (1.0, 1.0, 0.0))]}))
        (self.root / 'landblock_scenery.bin').write_bytes(_acpl({BLOCK: [(SLAB, self.slab_local)],
                                                                  0x0DBA: [(SLAB, (5.0, 5.0, 0.0)),
                                                                          (SLAB, (5.0, 0.001, 0.0))]}))
        (self.root / 'landblock_envcells.bin').write_bytes(_acec({BLOCK: [(CLUSTER, self.cell_local)]}))

    def native(self, local):
        return seeds.native_centimetres(BLOCK, tuple(_f32(value) for value in local))

    def run_check(self, rendered):
        outdoor, cells = seeds.load_natives(self.root, {copy.identity for copy in rendered},
                                            seeds.landblocks_near(copy.absolute for copy in rendered))
        return seeds.check(rendered, outdoor, cells, max_lift_cm=100)

    def test_seed_matches_the_runtime_hash_of_a_native_placement(self):
        # AcSandstoneVariationTests' accepted placement: landblock 0x7E62, float local metres.
        local = tuple(_f32(value) for value in (102.04, 174.172, 12.0))
        self.assertEqual(seeds.placement_seed(0x020006D1, seeds.native_centimetres(0x7E62, local)), 46744)
        self.assertEqual(seeds.landblock_of(seeds.native_centimetres(0x7E62, local)), 0x7E62)

    def test_presentation_offsets_keep_the_native_seed(self):
        campfire = self.native(self.campfire_local)
        seed = seeds.placement_seed(CAMPFIRE, campfire)
        slab = self.native(self.slab_local)
        result = self.run_check([
            # Rendered at a rounded centimetre above its native zero, with no copy beneath.
            seeds.Rendered(CAMPFIRE, (campfire[0] + 0.3, campfire[1], 0.6), seed),
            # Road-lifted 40 cm and a streamed copy at the native point: one placement.
            seeds.Rendered(SLAB, (slab[0], slab[1], slab[2] + 40.0), seeds.placement_seed(SLAB, slab)),
            seeds.Rendered(SLAB, slab, seeds.placement_seed(SLAB, slab)),
        ])
        self.assertEqual(result.errors, [])
        self.assertEqual(result.presented, 2)
        self.assertEqual(len(result.placements), 2)
        self.assertNotEqual(seed, seeds.placement_seed(CAMPFIRE, (campfire[0], campfire[1], 0.6)))

    def test_a_copy_rendered_across_a_landblock_edge_finds_its_native_placement(self):
        # 0x0DBA's slab 1 mm north of its south edge renders 0.3 cm across it, in 0x0DB9.
        native = seeds.native_centimetres(0x0DBA, (_f32(5.0), _f32(0.001), 0.0))
        rendered = (native[0], native[1] + 0.3, 0.0)
        self.assertEqual(seeds.landblock_of(native), 0x0DBA)
        self.assertEqual(seeds.landblock_of(rendered), 0x0DB9)
        good = self.run_check([seeds.Rendered(SLAB, rendered, seeds.placement_seed(SLAB, native))])
        self.assertEqual((good.errors, good.server_only, len(good.placements)), ([], [], 1))
        bad = self.run_check([seeds.Rendered(SLAB, rendered, seeds.placement_seed(SLAB, rendered) ^ 1)])
        self.assertEqual((len(bad.errors), bad.server_only), (1, []))

    def test_a_wrong_seed_is_rejected(self):
        slab = self.native(self.slab_local)
        lifted_own = (slab[0], slab[1], slab[2] + 40.0)
        result = self.run_check([seeds.Rendered(SLAB, lifted_own, seeds.placement_seed(SLAB, lifted_own))])
        self.assertEqual(len(result.errors), 1)
        self.assertIn('seed mismatch', result.errors[0])

    def test_a_cell_static_without_the_channel_is_not_a_missing_binding(self):
        result = self.run_check([seeds.Rendered(CLUSTER, self.native(self.cell_local), None, 'slot 7 of 2')])
        self.assertEqual(result.errors, [])
        self.assertEqual(len(result.cell_statics), 1)

    def test_an_unseeded_outdoor_placement_is_a_missing_binding(self):
        result = self.run_check([seeds.Rendered(SLAB, self.native(self.slab_local), None, 'actor A slot 7 of 2')])
        self.assertEqual(len(result.errors), 1)
        self.assertIn('Missing seed binding', result.errors[0])
        self.assertIn('actor A', result.errors[0])
        stray = self.run_check([seeds.Rendered(CLUSTER, (100.0, -100.0, 0.0), None)])
        self.assertIn('no known placement', stray.errors[0])

    def test_a_server_only_copy_is_listed_unverified_not_passed(self):
        # The runtime seeds it from the server origin, which its transform does not reproduce.
        where = (BLOCK >> 8) * 19200.0 + 500.0, -((BLOCK & 0xFF) * 19200.0 + 500.0), 0.0
        result = self.run_check([seeds.Rendered(SLAB, where, seeds.placement_seed(SLAB, where))])
        self.assertEqual((result.errors, result.placements, len(result.server_only)), ([], {}, 1))

if __name__ == '__main__':
    unittest.main()

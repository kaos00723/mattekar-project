"""ACUI kit importer (#8689): upstream set plus overlay into the kit folder and the skin manifest."""
import json
import tempfile
import unittest
from pathlib import Path

from tools.interface_art import acui_kit, png_rgba


def _write_set(root: Path, texture_set: int, pieces: dict):
    folder = root / 'assets' / str(texture_set)
    folder.mkdir(parents=True, exist_ok=True)
    for name, piece in pieces.items():
        if '/' not in piece['file']:
            (folder / piece['file']).write_bytes(png_rgba.encode(1, 1, bytes(4)))
    (folder / 'manifest.json').write_text(json.dumps({'set': texture_set, 'pieces': pieces}), encoding='utf-8')


def _piece(name, draw='whole', family=None, state=None, pad=0, file=None):
    piece = {'file': file or name + '.png', 'draw': draw, 'w': 32, 'h': 16, 'design': {'pad': pad},
             'family': family or name, 'state': state}
    if draw == 'nine-slice':
        piece['margins'] = [4, 3, 4, 3]
    return piece


class AcuiKitTests(unittest.TestCase):
    def setUp(self):
        self._directory = tempfile.TemporaryDirectory()
        self.root = Path(self._directory.name)
        self.upstream = self.root / 'ACUI'
        self.out = self.root / 'out'
        self.skin = self.root / 'skin.acui.json'
        (self.upstream / 'LICENSE').parent.mkdir(parents=True)
        (self.upstream / 'LICENSE').write_text('MIT License', encoding='utf-8')

    def tearDown(self):
        self._directory.cleanup()

    def _build(self, overlays=(), other_sets=()):
        return acui_kit.build(self.upstream, overlays, 160, source=self.out, skin=self.skin, commit='abc123',
                              other_sets=other_sets)

    def test_other_sets_carry_their_texel_sizes_beside_the_base_layout(self):
        for texture_set in (80, 160):
            scale = texture_set / 100
            frame = _piece('frame_thin', 'nine-slice', pad=8)
            frame.update(w=round(40 * scale), h=round(30 * scale), margins=[round(12 * scale)] * 4)
            pieces = {'frame_thin': frame, 'tab_ready': _piece('tab_ready', 'nine-slice', family='tab', state='ready')}
            if texture_set == 80:
                pieces['only_small'] = _piece('only_small')
            _write_set(self.upstream, texture_set, pieces)
            (self.upstream / f'assets/{texture_set}/tab_ready.png').write_bytes(
                png_rgba.encode(1, 1, bytes([0x90, 0x78, 0x54, 0xFF])))
        overlay = self.root / 'art'
        for texture_set in (80, 160):
            _write_set(overlay, texture_set, {'toast': _piece('toast', 'nine-slice')})
        document = self._build([overlay], other_sets=(80,))

        self.assertEqual(document['sets'], [{'set': 80, 'texelsPerUnit': 0.8, 'assetRoot': '/Game/Mattekar/UI/AcuiKit/Set80'}])
        pieces = {entry['name']: entry for entry in document['pieces']}
        self.assertNotIn('only_small', pieces)
        self.assertEqual(pieces['frame_thin']['size'], [64, 48])
        self.assertEqual(pieces['frame_thin']['sets'], {'80': {'size': [32, 24], 'margins': [10, 10, 10, 10]}})
        self.assertIn('80', pieces['toast']['sets'])
        self.assertIn('80', pieces['tab_ready_frame']['sets'])
        textures = {(texture['name'], texture.get('set')): texture for texture in acui_kit.validate_source(self.out)['textures']}
        self.assertEqual(textures[('frame_thin', 80)]['file'], 'Set80/frame_thin.png')
        self.assertEqual(textures[('toast', 80)]['origin'], 'overlay0')
        self.assertNotIn(('only_small', 80), textures)
        self.assertFalse((self.out / 'Set80/only_small.png').exists())
        self.assertEqual((self.out / 'Set80/toast.png').read_bytes(), (overlay / 'assets/80/toast.png').read_bytes())

        # A set dropped from the import takes its folder with it.
        self._build([overlay])
        self.assertFalse((self.out / 'Set80').exists())

    def test_import_merges_overlay_and_excludes_retail_and_logo(self):
        _write_set(self.upstream, 160, {
            'frame_thin': _piece('frame_thin', 'nine-slice', pad=8),
            'tile_stone': _piece('tile_stone', 'tile'),
            'gem_on': _piece('gem_on', family='gem', state='on', pad=14),
            'sym_wiki_sm': _piece('sym_wiki_sm'),
            'stance': _piece('stance', file='../game/stance.png'),
        })
        overlay = self.root / 'art'
        _write_set(overlay, 160, {'gem_on': _piece('gem_on', family='gem', state='on', pad=10),
                                  'toast': _piece('toast', 'nine-slice')})
        (overlay / 'provenance.json').write_text(json.dumps({'author': 'Mattekar contributors'}), encoding='utf-8')
        document = self._build([overlay])

        pieces = {entry['name']: entry for entry in document['pieces']}
        self.assertEqual(sorted(pieces), ['frame_thin', 'frame_thin_rail', 'frame_thin_shade', 'gem_on', 'tile_stone',
                                          'toast'])
        self.assertEqual(pieces['gem_on']['pad'], 10.0)
        self.assertEqual(pieces['frame_thin']['margins'], [4, 3, 4, 3])
        self.assertEqual(document['texelsPerUnit'], 1.6)
        self.assertIs(document['premultiplied'], True)
        self.assertEqual(json.loads(self.skin.read_text(encoding='utf-8')), document)
        provenance = acui_kit.validate_source(self.out)
        origins = {texture['name']: texture for texture in provenance['textures']}
        self.assertEqual(origins['gem_on']['origin'], 'overlay0')
        self.assertEqual(origins['tile_stone']['address'], 'wrap')
        self.assertIs(origins['frame_thin']['mips'], False)
        self.assertEqual((self.out / 'gem_on.png').read_bytes(), (overlay / 'assets/160/gem_on.png').read_bytes())
        self.assertTrue((self.out / 'LICENSE.ACUI').is_file())

    def test_meters_draw_with_fixed_end_caps_as_the_layouts_do(self):
        _write_set(self.upstream, 160, {
            'meter_xp_full': _piece('meter_xp_full', family='meter_xp', state='full', pad=4),
            'vital_health_full_13': _piece('vital_health_full_13', family='vital_health_full', state='13'),
        })
        pieces = {entry['name']: entry for entry in self._build()['pieces']}
        self.assertEqual(pieces['meter_xp_full']['draw'], 'nine-slice')
        self.assertEqual(pieces['meter_xp_full']['margins'], [14, 0, 14, 0])
        self.assertEqual(pieces['vital_health_full_13']['draw'], 'whole')

    def test_reimport_drops_pieces_upstream_removed(self):
        _write_set(self.upstream, 160, {'frame_thin': _piece('frame_thin'), 'old': _piece('old')})
        self._build()
        _write_set(self.upstream, 160, {'frame_thin': _piece('frame_thin')})
        (self.upstream / 'assets/160/old.png').unlink()
        self._build()
        self.assertFalse((self.out / 'old.png').exists())
        self.assertEqual([texture['name'] for texture in acui_kit.validate_source(self.out)['textures']],
                         ['frame_thin', 'frame_thin_rail', 'frame_thin_shade'])

    def test_tab_pieces_split_into_frame_and_face_mask(self):
        # One frame pixel (red well above blue), one face pixel (grey, half alpha), one clear pixel.
        pixels = bytes([0x90, 0x78, 0x54, 0xFF, 0x20, 0x20, 0x22, 0x80, 0, 0, 0, 0])
        _write_set(self.upstream, 160, {'tab_ready': _piece('tab_ready', 'nine-slice', family='tab', state='ready'),
                                        'frame_thin': _piece('frame_thin', 'nine-slice')})
        (self.upstream / 'assets/160/tab_ready.png').write_bytes(png_rgba.encode(3, 1, pixels))
        document = self._build()

        pieces = {entry['name']: entry for entry in document['pieces']}
        self.assertEqual(sorted(pieces), ['frame_thin', 'frame_thin_rail', 'frame_thin_shade', 'tab_ready',
                                          'tab_ready_face_mask', 'tab_ready_frame'])
        self.assertEqual((pieces['tab_ready_frame']['family'], pieces['tab_ready_frame']['state']), ('tab_frame', 'ready'))
        self.assertEqual(pieces['tab_ready_face_mask']['family'], 'tab_face_mask')
        self.assertEqual(pieces['tab_ready_frame']['margins'], [4, 3, 4, 3])
        frame = png_rgba.decode((self.out / 'tab_ready_frame.png').read_bytes())[2]
        mask = png_rgba.decode((self.out / 'tab_ready_face_mask.png').read_bytes())[2]
        self.assertEqual(frame, bytes([0x90, 0x78, 0x54, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0]))
        self.assertEqual(mask, bytes([0, 0, 0, 0, 0, 0, 0, 0x80, 0, 0, 0, 0]))
        origins = {texture['name']: texture for texture in acui_kit.validate_source(self.out)['textures']}
        self.assertEqual((origins['tab_ready_frame']['origin'], origins['tab_ready_frame']['derived_from']),
                         ('derived', 'tab_ready'))

    def test_window_frame_splits_into_rail_and_inner_shade_without_its_outer_dark_line(self):
        # An 11 square frame in rings from the outside in, as set 160 draws one: clear, a soft and a solid dark line
        # outside the rail, the rail (gold), a dark line inside it, then the soft shade in the middle.
        clear, soft, black = (0, 0, 0, 0), (0, 0, 0, 153), (0, 0, 0, 255)
        gold, shade = (144, 120, 84, 255), (0, 0, 0, 53)
        rings = [clear, soft, black, gold, black, shade]
        size = 11

        def ring(x, y):
            return rings[min(x, y, size - 1 - x, size - 1 - y)]

        pixels = bytes(value for y in range(size) for x in range(size) for value in ring(x, y))
        _write_set(self.upstream, 160, {'frame_thin': _piece('frame_thin', 'nine-slice', pad=8)})
        (self.upstream / 'assets/160/frame_thin.png').write_bytes(png_rgba.encode(size, size, pixels))
        pieces = {entry['name']: entry for entry in self._build()['pieces']}

        self.assertEqual((pieces['frame_thin_rail']['family'], pieces['frame_thin_shade']['family']),
                         ('frame_thin_rail', 'frame_thin_shade'))
        self.assertEqual(pieces['frame_thin_rail']['margins'], pieces['frame_thin']['margins'])
        self.assertEqual(pieces['frame_thin_rail']['pad'], 8.0)
        rail = png_rgba.decode((self.out / 'frame_thin_rail.png').read_bytes())[2]
        inner = png_rgba.decode((self.out / 'frame_thin_shade.png').read_bytes())[2]
        middle = slice(5 * size * 4, 6 * size * 4)
        self.assertEqual(rail[middle], bytes(value for pixel in [clear] * 3 + [gold] + [clear] * 3 + [gold] + [clear] * 3
                                             for value in pixel))
        self.assertEqual(inner[middle], bytes(value for pixel in [clear] * 4 + [black, shade, black] + [clear] * 4
                                              for value in pixel))

    def test_changed_bytes_are_rejected(self):
        _write_set(self.upstream, 160, {'frame_thin': _piece('frame_thin')})
        self._build()
        (self.out / 'frame_thin.png').write_bytes(b'other art')
        with self.assertRaisesRegex(ValueError, 'hash mismatch'):
            acui_kit.validate_source(self.out)

    def test_premultiply_png_scales_rgb_by_alpha_and_clears_hidden_colour(self):
        # Opaque gold, semi-transparent dark shadow, faint bright green fringe, and fully transparent green.
        pixels = bytes([
            200, 150, 80, 255,
            10, 8, 3, 153,
            0, 255, 0, 2,
            0, 255, 0, 0,
        ])
        premultiplied = acui_kit.premultiply_png(png_rgba.encode(4, 1, pixels))
        width, height, rgba = png_rgba.decode(premultiplied)
        self.assertEqual((width, height), (4, 1))
        self.assertEqual(rgba, bytes([
            200, 150, 80, 255,
            6, 5, 2, 153,
            0, 2, 0, 2,
            0, 0, 0, 0,
        ]))


if __name__ == '__main__':
    unittest.main()

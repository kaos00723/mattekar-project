"""Failures that would hide a retail tree or report a bound one as unreplaced."""
import json
import tempfile
import unittest
from pathlib import Path

from tools.rendition import catalog_v1 as catalog
from tools.world_art import audit_unreplaced_scenery as audit

FIR, SNOW_FIR, ROCK, HALL, SPARKLE, TRUNK = (
    0x02000101, 0x02000102, 0x02000103, 0x02000104, 0x02000105, 0x01000106)
# GfxObj bindings: PALM_TOP and PALM_TRUNK are bound parts; PALM_SETUP draws both (plus
# a non-drawing anchor) so it counts as replaced, HALF_PALM draws one bound part and one
# unbound one, so it is partial. FIR_COPY has FIR's composed geometry under other part
# DIDs and the same images; ORANGE_FIR has it with another texture.
PALM_TOP, PALM_TRUNK, ANCHOR, FROND = 0x01000301, 0x01000302, 0x01000303, 0x01000304
PALM_SETUP, HALF_PALM, FIR_COPY, ORANGE_FIR = 0x02000305, 0x02000306, 0x02000307, 0x02000308
GLASS_FIR = 0x02000309
NEEDLES, BARK, STONE, ORANGE = '0x05000001', '0x05000002', '0x05000003', '0x05000004'
FIR_SHAPE, ROCK_SHAPE = 'aaaaaaaaaaaaaaaa', 'bbbbbbbbbbbbbbbb'


def _catalog_binding(model, slug, family=catalog.PresentationFamily.WORLD_ART,
                     rendition=catalog.Rendition.REMASTERED):
    target_kind = catalog.AssetKind.GFX_OBJ if model >> 24 == 1 else catalog.AssetKind.SETUP

    def project(name):
        return catalog.AssetKey(catalog.Namespace.MATTEKAR, catalog.AssetKind.SETUP,
                                catalog.AssetIdentity.project_slug(name))
    record = catalog.RecordSpec(
        payload_key=project(slug + '-payload'),
        target_key=catalog.AssetKey(catalog.Namespace.AC_PORTAL, target_kind,
                                   catalog.AssetIdentity.did32(model)),
        family=family, rendition=rendition,
        expected_class='/Script/Engine.StaticMesh', paths=(f'/Game/Test/{slug}.{slug}',),
        bundle_key=project(slug), source_hash=bytes(32), authoring_hash=bytes(32),
        recipe_id='mattekar-test-v1', recipe_revision=1,
        provenance=catalog.ProvenanceKind.PROJECT_AUTHORED, license_id='MIT',
        relation=catalog.ProvidesRelation.EQUIVALENT_PAYLOAD,
        provides_contract='WorldArtSetupMeshV1', provides_contract_revision=1)
    bundle = catalog.BundleSpec(
        key=project(slug), rendition=rendition, family_mask=1 << int(family),
        members=(catalog.BundleMemberSpec(record.core_id()),),
        recipe_id=record.recipe_id, recipe_revision=record.recipe_revision)
    return record, bundle


def _catalog_bytes():
    bindings = [_catalog_binding(FIR, 'test-fir'), _catalog_binding(PALM_TOP, 'test-palm-top'),
                _catalog_binding(PALM_TRUNK, 'test-palm-trunk'),
                # A Classic-rendition binding of the rock must not count as a replacement.
                _catalog_binding(ROCK, 'test-rock', rendition=catalog.Rendition.CLASSIC)]
    return catalog.build_catalog([record for record, _ in bindings], [bundle for _, bundle in bindings]).data


def _row(model, *, generated=0, building=0, objects=0, blocks=1, scale=(1.0, 1.0),
         terrain=None, parts=(), surfaces=(), clipmap=0, size=(1.0, 1.0, 1.0),
         has_drawing=True, effects=False, geometry=None, drawing=None, textures=(), material=None):
    counts = [0] * 32
    for terrain_type, count in (terrain or {}).items():
        counts[terrain_type] = count
    return {
        'model': f'0x{model:08X}', 'kind': 'setup' if model >> 24 == 2 else 'gfxobj',
        'generated_placements': generated, 'building_placements': building,
        'object_placements': objects, 'landblock_count': blocks,
        'scale_min': scale[0], 'scale_max': scale[1], 'terrain_counts': counts,
        'parts': list(parts), 'part_count': len(parts),
        'surface_texture_ids': list(surfaces), 'texture_ids': list(textures),
        'surface_ids': [], 'geometry_hash': geometry, 'material_hash': material,
        'part_geometry': [{'drawing': part not in (drawing or ()), 'geometry_hash': None}
                          for part in parts] if drawing is not None else None,
        'clipmap_surface_count': clipmap, 'has_drawing': has_drawing,
        'carries_effects': effects,
        'bounds': {'min': [0.0, 0.0, 0.0], 'max': list(size)},
    }


def _source():
    names = [f'terrain{index}' for index in range(32)]
    names[1], names[2] = 'Grassland', 'Snow'
    return {
        'schema': audit.SOURCE_SCHEMA, 'landblock_count': 4, 'terrain_names': names,
        'models': [
            _row(FIR, generated=500, terrain={1: 500}, parts=['0x01000201'],
                 surfaces=[NEEDLES, BARK], clipmap=1, size=(8.0, 8.0, 30.0), geometry=FIR_SHAPE,
                 textures=['0x06000001', '0x06000002'], material='f1f1f1f1f1f1f1f1'),
            _row(SNOW_FIR, generated=80, objects=2, blocks=3, scale=(0.5, 1.0),
                 terrain={2: 82}, parts=['0x01000202'], surfaces=[NEEDLES, BARK],
                 clipmap=1, size=(8.0, 8.0, 30.0)),
            _row(ROCK, generated=900, terrain={1: 900}, parts=['0x01000203'],
                 surfaces=[STONE], size=(3.0, 2.0, 1.5), geometry=ROCK_SHAPE),
            _row(HALL, building=4, blocks=4, parts=['0x01000204'], surfaces=[STONE],
                 size=(20.0, 12.0, 9.0)),
            _row(SPARKLE, generated=5000, terrain={2: 5000}, parts=['0x01000205'],
                 surfaces=['0x05000009'], clipmap=1, size=(0.05, 0.05, 0.0), effects=True),
            _row(TRUNK, objects=6, blocks=2, surfaces=[BARK], size=(1.0, 1.0, 12.0)),
            _row(PALM_SETUP, generated=40, parts=[f'0x{PALM_TOP:08X}', f'0x{PALM_TRUNK:08X}',
                                                  f'0x{ANCHOR:08X}'],
                 drawing=[f'0x{ANCHOR:08X}'], clipmap=1, size=(4.0, 4.0, 9.0)),
            _row(HALF_PALM, generated=30, parts=[f'0x{PALM_TOP:08X}', f'0x{FROND:08X}'],
                 drawing=[], clipmap=1, size=(4.0, 4.0, 9.0)),
            _row(FIR_COPY, objects=20, parts=['0x01000209'], surfaces=['0x05000011'], clipmap=1,
                 size=(8.0, 8.0, 30.0), geometry=FIR_SHAPE, textures=['0x06000002', '0x06000001'],
                 material='f1f1f1f1f1f1f1f1'),
            # Same geometry and images, but another render state (say translucent): a variant.
            _row(GLASS_FIR, objects=5, parts=['0x0100020B'], surfaces=['0x05000012'], clipmap=1,
                 size=(8.0, 8.0, 30.0), geometry=FIR_SHAPE, textures=['0x06000001', '0x06000002'],
                 material='e2e2e2e2e2e2e2e2'),
            _row(ORANGE_FIR, objects=10, parts=['0x0100020A'], surfaces=[ORANGE], clipmap=1,
                 size=(8.0, 8.0, 30.0), geometry=FIR_SHAPE, textures=['0x06000009']),
        ],
    }


def _hex(model):
    return f'0x{model:08X}'


# Authored-prop roles: a bare GfxObj rock and a Setup stump with roles of their own; a
# two-part cairn Setup with no role whose parts both have one, placed once by a static
# object and once (as SCATTER) by the scenery generator; and a hive egg, whose kit draws
# only in an Olthoi cell.
FLAT_ROCK, STUMP, CAIRN_TOP, CAIRN_BASE = 0x01000401, 0x02000402, 0x01000403, 0x01000404
CAIRN, SCATTER, HIVE_EGG = 0x02000405, 0x02000406, 0x02000407
# A road sign (drawn only for a server object with its weenie class) and an acid geyser
# (refused on an instanced batch), placed by the generator.
ROAD_SIGN, ACID_GEYSER = 0x02000408, 0x02000409
POLICY = f"""
inline bool IsFittedFlowstone(ERole Role)
{{
	return Role == ERole::OlthoiFlowstonePair;
}}

inline bool RequiresOlthoiCellPlacement(ERole Role)
{{
	return Role == ERole::OlthoiHiveEgg;
}}

inline bool IsOlthoiRoomFixture(ERole Role)
{{
	return Role == ERole::OlthoiDripstoneHanging || RequiresOlthoiCellPlacement(Role) || IsFittedFlowstone(Role);
}}

inline constexpr FRoleEntry RoleEntries[] =
{{
	// {{0x0200FFFF, ERole::Commented}},
	{{0x{FLAT_ROCK:08X}, ERole::FlatRock}},
	{{0x{STUMP:08X}, ERole::TreeStump}}, {{0x{CAIRN_TOP:08X}, ERole::StoneCairn}},
	{{0x{CAIRN_BASE:08X}, ERole::RockPile}},
	{{0x{HIVE_EGG:08X}, ERole::OlthoiHiveEgg}},
	{{0x{ROAD_SIGN:08X}, ERole::RoadArrowSign}}, {{0x{ACID_GEYSER:08X}, ERole::OlthoiAcidGeyser}},
}};
"""


class AuthoredPropRoleTests(unittest.TestCase):
    def setUp(self):
        self.roles = audit.authored_prop_roles(POLICY)
        source = _source()
        cairn_parts = [_hex(CAIRN_TOP), _hex(CAIRN_BASE)]
        source['models'] = [
            _row(FLAT_ROCK, generated=31, size=(2.0, 2.0, 0.4)),
            _row(STUMP, objects=3, parts=['0x01000499'], size=(1.0, 1.0, 0.6)),
            _row(CAIRN, objects=2, parts=cairn_parts, size=(1.0, 1.0, 1.5)),
            _row(SCATTER, generated=7, objects=1, parts=cairn_parts, size=(1.0, 1.0, 1.5)),
            _row(HIVE_EGG, objects=1, size=(1.0, 1.0, 1.0)),
            _row(ROAD_SIGN, objects=4, size=(1.0, 1.0, 2.0)),
            _row(ACID_GEYSER, generated=3, objects=1, size=(1.0, 1.0, 1.0)),
        ]
        self.by_model = {entry['model']: entry for entry in audit.audit(source, {}, self.roles)['models']}

    def test_policy_roles_skip_comments_and_room_only_fixtures(self):
        self.assertEqual(self.roles, {FLAT_ROCK: 'FlatRock', STUMP: 'TreeStump', CAIRN_TOP: 'StoneCairn',
                                      CAIRN_BASE: 'RockPile', ACID_GEYSER: 'OlthoiAcidGeyser'})

    def test_a_model_with_its_own_role_is_replaced(self):
        for model, role in ((FLAT_ROCK, 'FlatRock'), (STUMP, 'TreeStump')):
            entry = self.by_model[_hex(model)]
            self.assertEqual((entry['category'], entry['replaced_by']), ('replaced', [f'authored-prop:{role}']))
        self.assertEqual(self.by_model[_hex(HIVE_EGG)]['category'], 'unreplaced')
        # The runtime refuses these kits on landblock placements, or on the generator's batches.
        self.assertEqual(self.by_model[_hex(ROAD_SIGN)]['category'], 'unreplaced')
        self.assertEqual(self.by_model[_hex(ACID_GEYSER)]['category'], 'partial')

    def test_a_composite_of_role_parts_is_replaced_only_where_it_can_split(self):
        cairn = self.by_model[_hex(CAIRN)]
        self.assertEqual(cairn['category'], 'replaced')
        self.assertEqual(cairn['replaced_by'], ['authored-prop:RockPile', 'authored-prop:StoneCairn'])
        # The generator's instanced copies keep retail's merged mesh.
        self.assertEqual(self.by_model[_hex(SCATTER)]['category'], 'partial')
        self.assertIn('instanced', self.by_model[_hex(SCATTER)]['reasons'][-1])


class AuditUnreplacedSceneryTests(unittest.TestCase):
    def setUp(self):
        self.bound = audit.bound_world_art_models(_catalog_bytes())
        self.report = audit.audit(_source(), self.bound)
        self.by_model = {entry['model']: entry for entry in self.report['models']}

    def category(self, model):
        return self.by_model[_hex(model)]['category']

    def test_only_remastered_world_art_bindings_count(self):
        self.assertEqual(self.bound, {FIR: ['test-fir'], PALM_TOP: ['test-palm-top'],
                                      PALM_TRUNK: ['test-palm-trunk']})
        self.assertEqual(self.category(FIR), 'replaced')
        self.assertEqual(self.category(ROCK), 'unreplaced')

    def test_setup_whose_drawn_parts_are_bound_gfxobjs_is_replaced(self):
        palm = self.by_model[_hex(PALM_SETUP)]
        self.assertEqual(palm['category'], 'replaced')
        self.assertEqual(palm['replaced_by'], ['test-palm-top', 'test-palm-trunk'])
        self.assertEqual(palm['unreplaced_parts'], [])

    def test_setup_with_some_drawn_parts_bound_is_partial(self):
        half = self.by_model[_hex(HALF_PALM)]
        self.assertEqual(half['category'], 'partial')
        self.assertEqual(half['replaced_by'], ['test-palm-top'])
        self.assertEqual(half['unreplaced_parts'], [_hex(FROND)])

    def test_exact_geometry_alias_is_a_binding_or_a_material_variant(self):
        copy = self.by_model[_hex(FIR_COPY)]
        self.assertEqual(copy['category'], 'binding-only')
        self.assertEqual(copy['exact_fit'], {'model': _hex(FIR), 'assets': ['test-fir'],
                                             'match': 'same-geometry-same-texture'})
        orange = self.by_model[_hex(ORANGE_FIR)]
        self.assertEqual(orange['category'], 'material-variant')
        self.assertEqual(orange['exact_fit']['match'], 'same-geometry-different-material')
        self.assertEqual(self.category(GLASS_FIR), 'material-variant')
        # Geometry no replaced model has is a true miss, even with a matching shape class.
        rock = self.by_model[_hex(ROCK)]
        self.assertIsNone(rock['exact_fit'])
        self.assertEqual(rock['category'], 'unreplaced')

    def test_classification_and_sibling(self):
        snow_fir = self.by_model[_hex(SNOW_FIR)]
        self.assertEqual((snow_fir['category'], snow_fir['class']), ('unreplaced', 'tree-or-foliage'))
        self.assertEqual(snow_fir['shape'], 'tree')
        self.assertEqual(snow_fir['placements'], 82)
        self.assertEqual(snow_fir['closest_bound_sibling']['assets'], ['test-fir'])
        self.assertEqual(snow_fir['closest_bound_sibling']['shared'], 'surface-texture')
        self.assertEqual(snow_fir['dominant_terrains'][0]['terrain'], 'Snow')
        self.assertEqual(snow_fir['scale_range'], [0.5, 1.0])
        self.assertEqual(self.by_model[_hex(ROCK)]['class'], 'rock-or-prop')
        self.assertEqual(self.by_model[_hex(HALL)]['class'], 'building')
        self.assertEqual(self.by_model[_hex(SPARKLE)]['class'], 'tiny-or-effect')
        trunk = self.by_model[_hex(TRUNK)]
        self.assertEqual((trunk['kind'], trunk['class']), ('gfxobj', 'tree-or-foliage'))

    def test_ranking_puts_cheap_fixes_first_then_foliage_then_placements(self):
        order = [entry['model'] for entry in self.report['models']]
        self.assertEqual(order, [_hex(model) for model in (
            FIR, PALM_SETUP, FIR_COPY, ORANGE_FIR, GLASS_FIR, HALF_PALM, SNOW_FIR, TRUNK, ROCK, HALL, SPARKLE)])
        self.assertEqual(self.report['category_counts'], {
            'replaced': 2, 'binding-only': 1, 'material-variant': 2, 'partial': 1, 'unreplaced': 5})

    def test_reports_are_written_and_ascii(self):
        with tempfile.TemporaryDirectory() as directory:
            json_path, md_path = audit.write_report(self.report, Path(directory), top=2)
            written = json.loads(json_path.read_bytes())
            self.assertEqual(written['schema'], audit.REPORT_SCHEMA)
            self.assertEqual(len(written['models']), 11)
            text = md_path.read_text(encoding='ascii')
            table = text.split('## Top')[1]
            rows = [line for line in table.splitlines() if line.startswith('| `')]
            # Replaced models stay out of the table; the top two are the cheapest fixes.
            self.assertEqual([row.split('`')[1] for row in rows], [_hex(FIR_COPY), _hex(ORANGE_FIR)])
            self.assertIn('same-geometry-same-texture', rows[0])
            self.assertIn('| binding-only | 1 |', text)

    def test_wrong_source_schema_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'source.json'
            path.write_text(json.dumps({'schema': 'other', 'models': []}), encoding='ascii')
            with self.assertRaises(ValueError):
                audit.load_source(path)


if __name__ == '__main__':
    unittest.main()

"""Permanent authored World Art binding for the authored temperate trees."""
import hashlib
import json
from pathlib import Path
from tools.rendition import catalog_v1 as catalog

CONTRACT = 'WorldArtSetupMeshV1'
SOURCE = Path(__file__).resolve().parents[2] / 'ue/SourceArt/Mattekar/Rendition/WorldArt/TemperateWind'
LFS_POINTER = b'version https://git-lfs.github.com/spec/v1\n'
SHRUB_STONE_MATERIAL = '/Game/Mattekar/Rendition/WorldArt/TemperateCorner/M_ShrubStone'


BROADLEAF_MESH_PATH = '/Game/Mattekar/Rendition/WorldArt/TemperateBroadleaf/temperate-wind-broadleaf/StaticMeshes/temperate-wind-broadleaf.temperate-wind-broadleaf'

CORNER_CONIFERS = {
    0x020002D3: 'temperate-perky-green-fir',
    0x02000256: 'temperate-perky-large-sapling',
    0x02000257: 'temperate-perky-sapling',
    0x02000258: 'temperate-perky-tiered-fir',
    0x020002D8: 'temperate-perky-blue-fir',
    0x020002D9: 'temperate-weathered-ochre-fir',
    0x020002DA: 'temperate-hanging-great-fir',
    0x020002DB: 'temperate-perky-tall-fir',
    0x020003A1: 'temperate-perky-giant-fir',
    # Snow/tundra and ice: the authored variants add resting snow over colder greens.
    # These share the retail geometry of the sapling, blue, tiered and green firs...
    0x020003A2: 'snow-laden-sapling',
    0x020003A7: 'snow-laden-blue-fir',
    0x020003A4: 'snow-laden-tiered-fir',
    0x020012FB: 'snow-laden-green-fir',
    # ...while this one uses the 0x020003A2 parts at 2x, as 0x02000256 does 0x02000257's.
    0x020003A3: 'snow-laden-large-sapling',
}

# Retail setups that are exact duplicates of a bound conifer (same parts, textures and
# collision) reuse its payload under their own bundle.
CONIFER_ALIASES = {
    0x02000F06: 'temperate-perky-green-fir',
}

BROADLEAF_ALIASES = {
    # The extra three crown pieces fit inside 12FD's tiers and share their yellow leaf finish.
    0x0200009D: 'temperate-swamp-yellow-tree',
    # The small twin retains two native cylinders (020002D7 has one).
    0x020002DC: 'temperate-small-twin-broadleaf',
    # Same three visual parts as 0251 at 1.5x. Only the object mesh gets
    # the scale in AcWorldStreamerPlacements. Both 48 m cylinders belong to 0325.
    0x02000325: 'temperate-twin-trunk-broadleaf',
    # Same fork and bare crown as 04BE. The placement selects its olive finish.
    0x020012FF: 'temperate-forked-weeping-tree',
}

JUNGLE_FANS = {
    0x02000E71: 'jungle-split-evergreen-tree',
    0x02000E72: 'jungle-folded-evergreen-tree',
    0x020007DA: 'jungle-high-evergreen-tree',
    0x020007BF: 'jungle-striped-evergreen-tree',
}

# Same visible parts, shorter native cylinders.
JUNGLE_ALIASES = {
    0x020007BE: JUNGLE_FANS[0x02000E71],
    0x020007DB: JUNGLE_FANS[0x02000E72],
}

HANGING_ROOTS = {
    0x010009C5: 'vault-roots',
    0x01003E65: 'ink-drips',
}

# 02000186 uses the same part as 0100061D but has its own Academy banner.
TORN_HANGINGS = {
    0x0100061D: 'ochre-pennon',
    0x02000A8F: 'marked-hide',
    0x0100093A: 'split-pennon',
    0x01003133: 'ember-frieze',
    0x01003134: 'moss-frieze',
}

RIBBED_PODS = {
    0x020014B7: 'ribbed-pod-drift',
    0x02000A34: 'ribbed-pod-shore',
}

# These are individual dry Setups. Their leafy siblings and the desert shrub
# aliases keep their own seasonal bindings and geometry.
DRY_BROADLEAVES = {
    0x02000BAC: ('TemperateCorner', 'dry-open-broadleaf-tree'),
    0x02000BAD: ('TemperateCorner', 'dry-upright-broadleaf-tree'),
    0x02000BAE: ('DesertShrubs', 'dry-desert-shrub'),
}

# The two water trees are direct GfxObj placements alongside Setup 0A38.
TALL_FORKS = {
    0x02000A67: 'red-bole-fork-tree',
    0x010021BC: 'high-fan-water-tree',
    0x010021BD: 'split-fan-water-tree',
}

BANK_PLANTS = {
    0x02000A59: 'bank-turf',
    0x01000A6F: 'bank-shrub',
}

PALE_CLIFFS = {
    0x0100361E: 'cliff-ridge',
    0x0100361F: 'cliff-hook',
    0x01003620: 'cliff-hill',
    0x01003621: 'cliff-effigy',
    0x01003622: 'cliff-shelf',
}

NATURAL_DEADWOOD = {
    0x010036D8: 'deadwood-silver',
    0x010036D9: 'deadwood-russet',
    0x01004DA4: 'deadwood-arch',
    0x01004DA6: 'deadwood-cleft',
    0x01004DA7: 'deadwood-lean',
    0x01004D9E: 'deadwood-bridge',
    0x01004D9F: 'deadwood-barrel',
    0x01004DA0: 'deadwood-flare',
    0x01004DA1: 'deadwood-small-flare',
    0x01004DA2: 'deadwood-open-trough',
    0x01004DA3: 'deadwood-small-barrel',
    0x01004DA8: 'deadwood-splinter',
    0x01004DA9: 'deadwood-low-root',
    0x01004DAA: 'deadwood-high-root',
    0x01004DAB: 'deadwood-swept-root',
    0x01004DAC: 'deadwood-buttress-root',
    0x01004DAD: 'deadwood-crooked-root',
    0x01004DAE: 'deadwood-return-root',
}

# Each Setup uses one of three parts at a uniform DefaultScale. Static
# scenery applies placement scale only, so bake each size into its mesh.
MOSS_BLOCKS = {
    0x02000D93: ('moss-wedge', .532),
    0x02000D94: ('moss-block', 1.),
    0x02000D95: ('moss-spire', .54),
    0x02000D96: ('moss-block', .542),
    0x02000D97: ('moss-spire', .35),
    0x02000D98: ('moss-spire', 1.),
    0x02000D99: ('moss-wedge', .704),
    0x02000D9A: ('moss-block', .766),
    0x02000D9B: ('moss-spire', .728),
    0x02000D9C: ('moss-wedge', 1.),
    0x02000D9D: ('moss-wedge', .852),
    0x02000D9E: ('moss-block', .30),
    0x02000D9F: ('moss-block', .124),
    0x02000DA0: ('moss-block', .0580003),
    0x02000DA1: ('moss-wedge', .164),
    0x02000DA2: ('moss-wedge', .0920003),
    0x02000DA3: ('moss-spire', .192),
    0x02000DA4: ('moss-spire', .0760001),
}


def moss_mesh_name(setup):
    asset, scale = MOSS_BLOCKS[setup]
    return asset if scale == 1. else f'{asset}-{setup:08x}'


GIANT_FLOWERS = {
    0x02000583: 'giant-blades',
    0x020004C1: 'giant-violet',
    0x020004C2: 'giant-ruby',
}

FLOWERING_MOUNDS = {
    0x02001293: 'temperate-violet-mound',
    0x02001294: 'temperate-gold-mound',
}

# Early flora has its own Setup identities. Subtracting 0x2000 would
# replace the shrub with a tree and these flowers with broad bushes.
EARLY_FLOWERS = {
    0x02002246: 'copperthorn',
    0x020027A2: 'carmine-star',
    0x020027A3: 'violet-spire',
    0x020027A4: 'rose-spire',
}

DARKMOSS_SCENERY = {
    0x02001C39: 'darkmoss-fir-row',
    0x02001C3A: 'darkmoss-fir-bend',
    0x02001C37: 'fern-hummock',
    0x01003888: 'high-cattail-clumps',
    0x01003889: 'low-cattail-fringe',
    0x01004DDB: 'darkmoss-crescent',
    0x01004DDC: 'darkmoss-cushion',
    0x01004DDD: 'darkmoss-lobe',
    0x01004DA5: 'root-island',
    0x01004E10: 'flared-shrub',
}

CORNER_FOLIAGE = {
    **DARKMOSS_SCENERY,
    **JUNGLE_FANS,
    **FLOWERING_MOUNDS,
    **EARLY_FLOWERS,
    0x020003EA: 'temperate-bent-evergreen-tree',
    0x020003EB: 'temperate-small-bent-evergreen-tree',
    0x020003ED: 'temperate-low-green-wetland',
    0x020003EE: 'temperate-swamp-large-green-tree',
    0x020003EF: 'temperate-short-green-wetland',
    0x02000A38: 'forked-water-tree',
    0x020012FC: 'temperate-compact-yellow-wetland',
    0x020012FD: 'temperate-swamp-yellow-tree',
    0x0200062B: 'temperate-autumn-birch',
    0x0200062C: 'temperate-green-birch',
    0x020004BE: 'temperate-forked-weeping-tree',
    0x02000251: 'temperate-twin-trunk-broadleaf',
    0x020002D7: 'temperate-small-twin-broadleaf',
    0x02000A35: 'temperate-marae-broadleaf',
    0x02000B38: 'giant-mushroom-parasol',
    0x02000B39: 'giant-mushroom-flatcap',
    0x02000B3A: 'giant-mushroom-bellcap',
    0x02000B3B: 'giant-mushroom-dome',
    0x02000C68: 'shoreline-tall-parasol',
    0x02000C69: 'shoreline-flat-cap',
    0x02000C6A: 'shoreline-bell-cap',
    0x02000C6B: 'pale-bank-mushroom',
    0x02000CA4: 'fungus-pod-crimson',
    0x02000CA5: 'fungus-pod-green',
    0x02000CA6: 'fungus-pod-amber',
    # Fruiting orchard tree; native placements, scale and collision stay authoritative.
    0x02000322: 'yaraq-apple-tree',
    # Retail's "shrubs" here are small leafy trees (short trunk, full crown), so they bind
    # the leaf-atlas small broadleaf family rather than the ground-branching shrubs.
    0x02000240: 'temperate-woodland-broadleaf-tree',
    0x020002F1: 'academy-upright-broadleaf-tree',
    0x020003F8: 'academy-yellow-wildflower',
    0x020003D1: 'water-lily-plain',
    0x020003D2: 'water-lily-flowering',
    0x020003D3: 'shoreline-cattails',
    0x0200009E: 'academy-strap-leaf-rosette',
    0x020002F2: 'temperate-open-broadleaf-tree',
    0x020002F3: 'temperate-columnar-broadleaf-tree',
    0x020002F4: 'temperate-wide-broadleaf-tree',
    0x020002F5: 'temperate-round-broadleaf-tree',
    0x020007A2: 'temperate-low-bush',
    0x020007A3: 'temperate-violet-bush',
    0x020007A4: 'temperate-gold-bush',
    0x02001063: 'temperate-sparse-grass',
    0x02001064: 'temperate-world-fern',
    0x0200035F: 'temperate-shrub-stones',
    0x02001065: 'temperate-fern-stones',
}


# Exact geometry aliases (the scenery audit's same-geometry-same-texture fits): retail models whose
# drawn faces, UVs and surfaces equal a bound model's under other part DIDs. They reuse its payload
# under their own bundle; native collision, scale, scripts and gameplay identity stay their own
# (0x02001067 has no collision sphere where 0x02001064 has one). 0x010031AF is a bare GfxObj
# placement of the fern-stones geometry.
EXACT_ALIASES = {
    0x020007D9: 'temperate-small-bent-evergreen-tree',
    0x02001067: 'temperate-world-fern',
    0x02001C36: 'temperate-open-broadleaf-tree',
    0x02001C34: 'academy-upright-broadleaf-tree',
    0x02001C31: 'temperate-woodland-broadleaf-tree',
    0x02001003: 'temperate-round-broadleaf-tree',
    0x010031AF: 'temperate-fern-stones',
}


# These share visual parts, but retain each setup's distinct native collision/script.
MUSHROOM_ALIASES = {
    0x02000ABF: 'giant-mushroom-parasol',
    0x02000AC0: 'giant-mushroom-parasol',
    0x02000AC1: 'giant-mushroom-flatcap',
    0x02000AC2: 'giant-mushroom-flatcap',
    0x02000AC3: 'giant-mushroom-bellcap',
    0x02000AC4: 'giant-mushroom-bellcap',
    0x02000AC5: 'giant-mushroom-dome',
    0x02000AC6: 'giant-mushroom-dome',
    0x02000AC7: 'fungus-pod-crimson',
    0x02000AC9: 'fungus-pod-green',
    0x02000AC8: 'fungus-pod-amber',
}


def _lineage_hash(recipe, path, role):
    """A record's stable authoring lineage (ADR 0028): its recipe, contract, runtime path and role. The
    exact payload bytes stay pinned in the provenance file, so a re-export does not re-key its Base record."""
    return hashlib.sha256('\0'.join((recipe, CONTRACT, path, role)).encode('ascii')).digest()


def _content_sha256(path):
    """SHA-256 of a file's committed content. CI checks the GLBs out as LFS pointers, and a
    pointer's oid is that same digest, so the provenance check needs no LFS download."""
    data = path.read_bytes()
    if data.startswith(LFS_POINTER):
        for line in data.decode('ascii').splitlines():
            if line.startswith('oid sha256:'):
                return line[len('oid sha256:'):]
        raise ValueError(f'{path.name} is an LFS pointer without a sha256 oid')
    return hashlib.sha256(data).hexdigest()


def validate_shrub_stone_surface(source):
    """Bind the dedicated stone surface and its bounded coordinate-frame contract."""
    source = Path(source)
    record = json.loads((source/'temperate-shrub-stones.provenance.json').read_bytes())
    surface = record.get('surface',{})
    materials = ['/Game/Mattekar/Rendition/WorldArt/TemperateCorner/M_temperate_world_fern',
                 SHRUB_STONE_MATERIAL]
    if (record.get('provenance') != 'ProjectAuthored' or record.get('spdx_license') != 'MIT'
            or surface.get('shared_materials') != materials
            or surface.get('shader') != 'shrub-stone.hlsl'
            or surface.get('coordinate_frame') != 'WorldMinusObjectPositionBeforeFloat'):
        raise ValueError('Invalid shrub stone surface identity/frame')
    if _content_sha256(source/'shrub-stone.hlsl') != surface.get('shader_sha256'):
        raise ValueError('Shrub stone shader does not match provenance')
    return surface


def _tree_specs(source, asset, mesh_path, setup_did, recipe, revision, bundle_slug=None):
    provenance = json.loads((source / (asset + '.provenance.json')).read_bytes())
    if provenance['provenance'] != 'ProjectAuthored' or provenance['spdx_license'] != 'MIT':
        raise ValueError('Temperate tree must have original MIT provenance')
    if asset == 'temperate-shrub-stones':
        validate_shrub_stone_surface(source)
    if (asset == 'academy-low-open-fern' or asset in JUNGLE_FANS.values() or asset in EARLY_FLOWERS.values()
            or asset in FLOWERING_MOUNDS.values() or asset in GIANT_FLOWERS.values()
            or asset in RIBBED_PODS.values() or asset in BANK_PLANTS.values()
            or asset in NATURAL_DEADWOOD.values() or asset in PALE_CLIFFS.values()
            or setup_did in HANGING_ROOTS or setup_did in TORN_HANGINGS or setup_did in MOSS_BLOCKS):
        surface = provenance['surface']
        if (_content_sha256(source / surface['shader']) != surface['shader_sha256']
                or _content_sha256(source / (asset + '.mesh.json')) != provenance['promotion']['sha256']):
            raise ValueError(asset + ' surface or mesh payload does not match provenance')
    if _content_sha256(source / (asset + '.glb')) != provenance['export']['sha256']:
        raise ValueError('Temperate tree GLB does not match provenance')
    def project(slug):
        return catalog.AssetKey(catalog.Namespace.MATTEKAR, catalog.AssetKind.SETUP,
                                catalog.AssetIdentity.project_slug(slug))
    bundle_key = project(bundle_slug or asset)
    record = catalog.RecordSpec(
        payload_key=project((moss_mesh_name(setup_did) if setup_did in MOSS_BLOCKS else asset) + '-payload'),
        target_key=catalog.AssetKey(catalog.Namespace.AC_PORTAL,
                                   catalog.AssetKind.GFX_OBJ if setup_did >> 24 == 1 else catalog.AssetKind.SETUP,
                                   catalog.AssetIdentity.did32(setup_did)),
        family=catalog.PresentationFamily.WORLD_ART,
        rendition=catalog.Rendition.REMASTERED,
        expected_class='/Script/Engine.StaticMesh', paths=(mesh_path,),
        bundle_key=bundle_key, source_hash=_lineage_hash(recipe, mesh_path, 'source-v1'),
        authoring_hash=_lineage_hash(recipe, mesh_path, 'authoring-v1'),
        recipe_id=recipe, recipe_revision=revision,
        provenance=catalog.ProvenanceKind.PROJECT_AUTHORED, license_id='MIT',
        relation=catalog.ProvidesRelation.EQUIVALENT_PAYLOAD,
        provides_contract=CONTRACT, provides_contract_revision=1)
    bundle = catalog.BundleSpec(
        key=bundle_key, rendition=catalog.Rendition.REMASTERED,
        family_mask=1 << int(catalog.PresentationFamily.WORLD_ART),
        members=(catalog.BundleMemberSpec(record.core_id()),),
        recipe_id=record.recipe_id, recipe_revision=record.recipe_revision)
    return (record,), (bundle,)


def build_specs():
    broadleaf = _tree_specs(SOURCE.with_name('TemperateBroadleaf'),
                            'temperate-wind-broadleaf', BROADLEAF_MESH_PATH, 0x02000246,
                            'mattekar-temperate-wind-broadleaf-v1', 1)
    records, bundles = broadleaf
    asset = 'jungle-canopy'
    mesh = f'/Game/Mattekar/Rendition/WorldArt/JungleCanopy/{asset}/StaticMeshes/{asset}.{asset}'
    canopy = _tree_specs(SOURCE.with_name('JungleCanopy'), asset, mesh, 0x020007D4,
                         'mattekar-jungle-canopy-v1', 3)
    records += canopy[0]
    bundles += canopy[1]
    asset = 'olthoi-spire'
    mesh = f'/Game/Mattekar/Rendition/WorldArt/OlthoiSpire/{asset}/StaticMeshes/{asset}.{asset}'
    spire = _tree_specs(SOURCE.with_name('OlthoiSpire'), asset, mesh, 0x02000AB6,
                        'mattekar-olthoi-spire-v1', 1)
    records += spire[0]
    bundles += spire[1]
    asset = 'hooked-volcanic'
    mesh = f'/Game/Mattekar/Rendition/WorldArt/HookedVolcanic/{asset}/StaticMeshes/{asset}.{asset}'
    hooked = _tree_specs(SOURCE.with_name('HookedVolcanic'), asset, mesh, 0x020007BC,
                         'mattekar-hooked-volcanic-v1', 1)
    records += hooked[0]
    bundles += hooked[1]
    # The two floe models share profiles but have distinct placement origins.
    for asset, did in (('ice-cleft', 0x020007E1), ('ice-sail', 0x020007E2),
                       ('ice-ledge', 0x020007E3), ('ice-antler', 0x020007E4),
                       ('ice-antler-floe', 0x01001B2A), ('ice-sail-floe', 0x01001BB2)):
        mesh = f'/Game/Mattekar/Rendition/WorldArt/IceTrees/{asset}/StaticMeshes/{asset}.{asset}'
        ice = _tree_specs(SOURCE.with_name('IceTrees'), asset, mesh, did,
                          'mattekar-ice-trees-v1', 1)
        records += ice[0]
        bundles += ice[1]
    for asset, did in (('berg-tower', 0x010036E6), ('berg-divide', 0x010036E7),
                       ('berg-saddle', 0x010036E8), ('berg-rifts', 0x010036E9),
                       ('floe-pan', 0x0100369E), ('floe-raft', 0x0100369F), ('floe-ridge', 0x010036A0)):
        mesh = f'/Game/Mattekar/Rendition/WorldArt/SeaIce/{asset}/StaticMeshes/{asset}.{asset}'
        sea_ice = _tree_specs(SOURCE.with_name('SeaIce'), asset, mesh, did, 'mattekar-sea-ice-v1', 1)
        records += sea_ice[0]
        bundles += sea_ice[1]
    for did, asset in HANGING_ROOTS.items():
        mesh = f'/Game/Mattekar/Rendition/WorldArt/HangingRoots/{asset}/StaticMeshes/{asset}.{asset}'
        roots = _tree_specs(SOURCE.with_name('HangingRoots'), asset, mesh, did, 'mattekar-hanging-roots-v1', 1)
        records += roots[0]
        bundles += roots[1]
    # The two passage screens differ only in their native collision marker.
    # Animated webs stay on their skeletal rigs, dressed by AcAuthoredPropCatalog.
    for asset, did in (('silk-veil', 0x0100093B), ('silk-left', 0x0100298A),
                       ('silk-right', 0x0100298B), ('silk-bank', 0x0100298C),
                       ('silk-rise', 0x010029A2), ('silk-arch', 0x01002995),
                       ('silk-net', 0x010029A4), ('silk-fork', 0x010029A5),
                       ('silk-wide-a', 0x01002A22), ('silk-wide-b', 0x01002A23),
                       ('silk-small-b', 0x01002A24), ('silk-wide-c', 0x01002A25),
                       ('silk-small-c', 0x01002A26), ('silk-small-a', 0x01002A27),
                       ('silk-screen', 0x02000CCE), ('silk-screen', 0x02000D34),
                       ('cocoon-pod', 0x010029AC), ('cocoon-rest', 0x02000CD1),
                       ('cocoon-standing', 0x02000CDA)):
        family = 'SilkPods' if asset.startswith('cocoon-') else 'SilkWebs'
        mesh = f'/Game/Mattekar/Rendition/WorldArt/{family}/{asset}/StaticMeshes/{asset}.{asset}'
        silk = _tree_specs(SOURCE.with_name(family), asset, mesh, did, 'mattekar-silk-v1', 1,
                           'silk-screen-d34' if did == 0x02000D34 else None)
        records += silk[0]
        bundles += silk[1]
    for did, asset in TORN_HANGINGS.items():
        mesh = f'/Game/Mattekar/Rendition/WorldArt/TornHangings/{asset}/StaticMeshes/{asset}.{asset}'
        cloth = _tree_specs(SOURCE.with_name('TornHangings'), asset, mesh, did, 'mattekar-torn-hangings-v1', 1)
        records += cloth[0]
        bundles += cloth[1]
    for asset, did in (('snow-crag-pair', 0x010036AD), ('snow-crag', 0x010036AE),
                       ('floe-crag-pair', 0x01003A6B), ('floe-bluff-pair', 0x01003A6C),
                       ('floe-crag', 0x01003A6D)):
        mesh = f'/Game/Mattekar/Rendition/WorldArt/SnowRocks/{asset}/StaticMeshes/{asset}.{asset}'
        stone = _tree_specs(SOURCE.with_name('SnowRocks'), asset, mesh, did,
                            'mattekar-snow-rocks-v1', 1)
        records += stone[0]
        bundles += stone[1]
    # The cleft menhir in this folder remains an authored prop.
    for asset, did in (('violet-spike', 0x020008E2), ('banded-spike', 0x020008DE),
                       ('moss-crater', 0x0100424B)):
        mesh = f'/Game/Mattekar/Rendition/WorldArt/DarkCrags/{asset}/StaticMeshes/{asset}.{asset}'
        stone = _tree_specs(SOURCE.with_name('DarkCrags'), asset, mesh, did,
                            'mattekar-dark-crags-v1', 1)
        records += stone[0]
        bundles += stone[1]
    # Only the green fir. The two farmed snow pines remain authored props.
    fir = _tree_specs(SOURCE.with_name('SnowTrees'), 'darkmoss-fir',
                      '/Game/Mattekar/Rendition/WorldArt/SnowTrees/darkmoss-fir/StaticMeshes/darkmoss-fir.darkmoss-fir',
                      0x02000C65, 'mattekar-darkmoss-fir-v1', 1)
    records += fir[0]
    bundles += fir[1]
    for asset, setup in (('red-snag', 0x020012FE), ('red-spire', 0x0200129A), ('red-fir', 0x0200129B)):
        mesh = f'/Game/Mattekar/Rendition/WorldArt/RedGiants/{asset}/StaticMeshes/{asset}.{asset}'
        giant = _tree_specs(SOURCE.with_name('RedGiants'), asset, mesh, setup,
                            'mattekar-red-forest-giants-v1', 1)
        records += giant[0]
        bundles += giant[1]
    for setup, asset in RIBBED_PODS.items():
        mesh = f'/Game/Mattekar/Rendition/WorldArt/RibbedPods/{asset}/StaticMeshes/{asset}.{asset}'
        pod = _tree_specs(SOURCE.with_name('RibbedPods'), asset, mesh, setup,
                          'mattekar-ribbed-pods-v1', 1)
        records += pod[0]
        bundles += pod[1]
    for setup, (folder, asset) in DRY_BROADLEAVES.items():
        source = SOURCE.with_name(folder)
        provenance = json.loads((source / (asset + '.provenance.json')).read_bytes())
        if (_content_sha256(SOURCE.with_name('TemperateCorner') / 'dry_bark.hlsl') != provenance['surface']['shader_sha256']
                or _content_sha256(source / (asset + '.mesh.json')) != provenance['promotion']['sha256']):
            raise ValueError(asset + ' dry bark or mesh payload does not match provenance')
        mesh = f'/Game/Mattekar/Rendition/WorldArt/{folder}/{asset}/StaticMeshes/{asset}.{asset}'
        dry = _tree_specs(source, asset, mesh, setup, 'mattekar-dry-broadleaf-v1', 1)
        records += dry[0]
        bundles += dry[1]
    for model, asset in TALL_FORKS.items():
        source = SOURCE.with_name('TallForks')
        provenance = json.loads((source / (asset + '.provenance.json')).read_bytes())
        bark = 'red_bole.hlsl' if model == 0x02000A67 else 'river_bark.hlsl'
        if (_content_sha256(source / (asset + '.mesh.json')) != provenance['promotion']['sha256']
                or _content_sha256(source / bark) != provenance['surface']['shader_sha256']
                or _content_sha256(source / 'fork_leaf.hlsl') != provenance['surface']['leaf_sha256']):
            raise ValueError(asset + ' surface or mesh payload does not match provenance')
        mesh = f'/Game/Mattekar/Rendition/WorldArt/TallForks/{asset}/StaticMeshes/{asset}.{asset}'
        forks = _tree_specs(source, asset, mesh, model, 'mattekar-tall-forks-v1', 1)
        records += forks[0]
        bundles += forks[1]
    for model, asset in BANK_PLANTS.items():
        mesh = f'/Game/Mattekar/Rendition/WorldArt/BankPlants/{asset}/StaticMeshes/{asset}.{asset}'
        plants = _tree_specs(SOURCE.with_name('BankPlants'), asset, mesh, model,
                             'mattekar-bank-plants-v1', 1)
        records += plants[0]
        bundles += plants[1]
    for model, asset in PALE_CLIFFS.items():
        mesh = f'/Game/Mattekar/Rendition/WorldArt/PaleCliffs/{asset}/StaticMeshes/{asset}.{asset}'
        cliffs = _tree_specs(SOURCE.with_name('PaleCliffs'), asset, mesh, model,
                             'mattekar-pale-cliffs-v1', 1)
        records += cliffs[0]
        bundles += cliffs[1]
    for model, asset in NATURAL_DEADWOOD.items():
        mesh = f'/Game/Mattekar/Rendition/WorldArt/NaturalDeadwood/{asset}/StaticMeshes/{asset}.{asset}'
        wood = _tree_specs(SOURCE.with_name('NaturalDeadwood'), asset, mesh, model,
                           'mattekar-natural-deadwood-v1', 1)
        records += wood[0]
        bundles += wood[1]
    for setup, (asset, _) in MOSS_BLOCKS.items():
        name = moss_mesh_name(setup)
        mesh = f'/Game/Mattekar/Rendition/WorldArt/MossBlocks/{name}/StaticMeshes/{name}.{name}'
        stones = _tree_specs(SOURCE.with_name('MossBlocks'), asset, mesh, setup,
                             'mattekar-moss-blocks-v1', 1, bundle_slug=name)
        records += stones[0]
        bundles += stones[1]
    for setup, asset in GIANT_FLOWERS.items():
        mesh = f'/Game/Mattekar/Rendition/WorldArt/GiantFlowers/{asset}/StaticMeshes/{asset}.{asset}'
        flowers = _tree_specs(SOURCE.with_name('GiantFlowers'), asset, mesh, setup,
                              'mattekar-giant-flowers-v1', 1)
        records += flowers[0]
        bundles += flowers[1]
    aliases = {setup: (asset, f'{asset}-for-{setup:08x}')
               for setup, asset in (CONIFER_ALIASES | BROADLEAF_ALIASES | MUSHROOM_ALIASES
                                    | JUNGLE_ALIASES | EXACT_ALIASES).items()}
    primary = {setup: (asset, None) for setup, asset in (CORNER_CONIFERS | CORNER_FOLIAGE).items()}
    for setup, (asset, bundle_slug) in (primary | aliases).items():
        mesh = f'/Game/Mattekar/Rendition/WorldArt/TemperateCorner/{asset}/StaticMeshes/{asset}.{asset}'
        revision = (3 if asset == 'academy-strap-leaf-rosette' else
                    2 if asset == 'academy-upright-broadleaf-tree' else
                    4 if asset == 'temperate-world-fern' else
                    3 if asset in ('temperate-shrub-stones', 'temperate-fern-stones') else
                    2 if asset == 'temperate-low-bush' else 1)
        extra = _tree_specs(SOURCE.with_name('TemperateCorner'), asset, mesh, setup,
                            f'mattekar-{asset}-v{revision}', revision, bundle_slug)
        records += extra[0]
        bundles += extra[1]
    asset = 'academy-low-open-fern'
    mesh = f'/Game/Mattekar/Rendition/WorldArt/AcademyFern/{asset}/StaticMeshes/{asset}.{asset}'
    extra = _tree_specs(SOURCE.with_name('AcademyFern'), asset, mesh, 0x02000254,
                        'mattekar-academy-low-open-fern-v1', 1)
    records += extra[0]
    bundles += extra[1]
    asset = 'temperate-upright-fern-v1'
    mesh = f'/Game/Mattekar/Rendition/WorldArt/UprightFern/{asset}/StaticMeshes/{asset}.{asset}'
    extra = _tree_specs(SOURCE.with_name('UprightFern'), asset, mesh, 0x02000253,
                        'mattekar-temperate-upright-fern-v1', 1)
    return records + extra[0], bundles + extra[1]

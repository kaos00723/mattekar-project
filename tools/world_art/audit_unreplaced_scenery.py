"""Rank the outdoor models that still show retail geometry (issue #1578).

Joins the DAT-side source report written by `datpipe export-scenery-audit`
(every model the scenery generator places or a LandblockInfo entry instantiates,
with per-model placement, landblock, scale, terrain, surface, bounds, collision
facts and geometry fingerprints) against the committed rendition catalog's World
Art (Remastered) bindings, Setup and GfxObj records alike, and against the authored-prop
roles AcAuthoredPropPolicy.h assigns by model ID (a placed model with a role, or a
splittable composite whose parts have roles, draws the authored prop and hides retail's).
Every model gets a
replacement category -- replaced, binding-only, material-variant, partial or
unreplaced -- plus its scenery class, its closest bound sibling and any exact-fit
replaced model, and is written as JSON plus a short Markdown table. The DAT half
never changes, so rerun only this tool after a binding change.

    dotnet run --project datpipe/datpipe.csproj -- --dat dat --out out/scenery_audit export-scenery-audit
    py -B -m tools.world_art.audit_unreplaced_scenery --source out/scenery_audit/scenery_audit_source.json

Reference boundary: the inputs and outputs carry placement counts, DIDs,
dimensions, flags and one-way geometry fingerprints only; no retail geometry or
pixels are read or written.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from tools.rendition import catalog_v1 as catalog  # noqa: E402
from tools.rendition import catalog_v2  # noqa: E402
from tools.props import rank as prop_rank  # noqa: E402

REPORT_SCHEMA = 'mattekar.unreplaced-scenery-audit.v2'
SOURCE_SCHEMA = 'mattekar.scenery-audit-source.v1'
DEFAULT_CATALOG = ROOT / 'ue/Content/Mattekar/Rendition/Base/rendition_catalog.bin'

# Replacement category, in the order an art worker wants them: replaced needs nothing;
# binding-only is an exact geometry and material alias of a replaced model (a catalog
# binding is the whole job); material-variant is the same geometry with another
# material; partial has some drawn parts replaced by GfxObj bindings; unreplaced has none.
CATEGORY_ORDER = {'replaced': 0, 'binding-only': 1, 'material-variant': 2, 'partial': 3,
                  'unreplaced': 4}

# Scenery class rank: the audit exists to find trees and foliage, so they come first; a
# building is the least likely candidate for the World Art setup path.
CLASS_ORDER = {'tree-or-foliage': 0, 'rock-or-prop': 1, 'building': 2, 'tiny-or-effect': 3,
               'no-drawing': 4}

# Shape hints from the composed bounds: below SHRUB_HEIGHT_M is ground cover, below
# TREE_HEIGHT_M a shrub, and a crown taller than that (and taller than wide) a tree.
SHRUB_HEIGHT_M = 1.0
TREE_HEIGHT_M = 6.0
# Nothing under this extent is scenery a player can see; it is an effect anchor or a
# placeholder billboard (retail's snow and ice sparkles are 5 cm triangles).
TINY_EXTENT_M = 0.5


def bound_world_art_models(catalog_bytes: bytes) -> dict[int, list[str]]:
    """Model DID -> bundle slugs for every World Art (Remastered) binding in a catalog:
    0x02 Setup records and 0x01 GfxObj records (a GfxObj binding replaces that part
    wherever it is drawn, standalone or inside a setup)."""
    schema = int.from_bytes(catalog_bytes[4:6], 'little')
    parsed = catalog_v2.parse_mtrd(catalog_bytes) if schema == 2 else catalog.parse_mtrd(catalog_bytes)
    base = parsed if schema == 1 else parsed.base
    section = base.sections[catalog.SectionKind.RECORDS]
    bound: dict[int, list[str]] = {}
    for index in range(section.count):
        row = catalog.RECORD_STRUCT.unpack_from(section.payload, index * catalog.RECORD_STRUCT.size)
        target = base.keys[row[2]]
        if (row[3] != int(catalog.PresentationFamily.WORLD_ART)
                or row[4] != int(catalog.Rendition.REMASTERED)
                or target.namespace != catalog.Namespace.AC_PORTAL
                or target.kind not in (catalog.AssetKind.SETUP, catalog.AssetKind.GFX_OBJ)
                or target.identity.kind != catalog.IdentityKind.DID32):
            continue
        bundle = base.keys[row[12]]
        slug = bundle.identity.value if bundle.identity.kind == catalog.IdentityKind.PROJECT_SLUG else ''
        bound.setdefault(int(target.identity.value), []).append(str(slug))
    return {did: sorted(set(slugs)) for did, slugs in bound.items()}


# The Olthoi room fixtures draw only inside a hive cell the whole-room remaster owns
# (AcAuthoredPropComponent::Attach needs its room shell), never on outdoor scenery.
_ROOM_ONLY_PREDICATES = ('IsOlthoiRoomFixture', 'RequiresOlthoiCellPlacement', 'IsFittedFlowstone')
_ROLE_NAME = re.compile(r'ERole::(\w+)')
# Kits UAcAuthoredPropComponent::LoadParts refuses on every landblock placement, which keeps
# its native presentation: a road sign needs the server object's weenie class (the streamer
# passes none), the flame pillar needs a Part00 frame a scenery static does not have, and
# the dark crystal spire's static route is the World Art catalog's.
NATIVE_ON_LANDBLOCK_ROLES = frozenset({'RoadArrowSign', 'FlamePillar', 'DarkCrystalSpire'})
# Kits it refuses on an instanced batch only: the generator's copies of these stay native.
NATIVE_WHEN_INSTANCED_ROLES = frozenset({'OlthoiAcidBasin', 'OlthoiAcidGeyser'})


def _predicate_roles(policy_text: str, name: str) -> set[str]:
    start = policy_text.index(f'inline bool {name}(')
    return set(_ROLE_NAME.findall(policy_text[start:policy_text.index('\n}', start)]))


def authored_prop_roles(policy_text: str) -> dict[int, str]:
    """Model DID -> authored-prop role for every RoleEntries line in AcAuthoredPropPolicy.h
    whose kit can draw on a landblock placement. A bare GfxObj with a role draws its kit
    where it is placed on its own; a Setup with a role draws it wherever that Setup is placed."""
    roles = prop_rank.role_entries(policy_text)
    room_only = set().union(*(_predicate_roles(policy_text, name) for name in _ROOM_ONLY_PREDICATES))
    return {did: role for did, role in roles.items()
            if role not in room_only and role not in NATIVE_ON_LANDBLOCK_ROLES}


def load_source(path: Path) -> dict:
    source = json.loads(path.read_bytes())
    if source.get('schema') != SOURCE_SCHEMA:
        raise ValueError(f'{path} is not a {SOURCE_SCHEMA} report')
    return source


def _did(row: dict) -> int:
    return int(row['model'], 16)


def total_placements(row: dict) -> int:
    return int(row['generated_placements']) + int(row['building_placements']) + int(row['object_placements'])


def extents(row: dict) -> tuple[float, float, float] | None:
    bounds = row.get('bounds')
    if not bounds:
        return None
    return tuple(float(hi) - float(lo) for lo, hi in zip(bounds['min'], bounds['max']))


def dominant_terrains(row: dict, names: list[str], limit: int = 3) -> list[dict]:
    counts = row['terrain_counts']
    total = sum(counts) or 1
    ranked = sorted(range(len(counts)), key=lambda index: (-counts[index], index))
    return [{'terrain': names[index], 'type': index, 'share': round(counts[index] / total, 3)}
            for index in ranked[:limit] if counts[index]]


def closest_bound_sibling(row: dict, bound_rows: list[dict], slugs: dict[int, list[str]]) -> dict | None:
    """The replaced model this model most resembles: shared parts beat shared surface
    textures, which beat shared underlying images; ties go to the more placed sibling."""
    best = None
    for candidate in bound_rows:
        for relation, key in (('parts', 'parts'), ('surface-texture', 'surface_texture_ids'),
                              ('texture', 'texture_ids')):
            shared = sorted(set(row.get(key, ())) & set(candidate.get(key, ())))
            if not shared:
                continue
            score = (-['parts', 'surface-texture', 'texture'].index(relation), len(shared),
                     total_placements(candidate))
            if best is None or score > best[0]:
                best = (score, {'model': candidate['model'], 'assets': slugs[_did(candidate)],
                                'shared': relation, 'shared_ids': shared})
            break
    return None if best is None else best[1]


def shape(size: tuple[float, float, float] | None) -> str:
    if size is None:
        return 'unknown'
    height, footprint = size[2], max(size[0], size[1])
    if max(size) < TINY_EXTENT_M:
        return 'tiny'
    if height < SHRUB_HEIGHT_M:
        return 'ground-cover'
    if height >= TREE_HEIGHT_M and height > footprint:
        return 'tree'
    return 'shrub' if height < TREE_HEIGHT_M else 'wide'


def scenery_class(row: dict, sibling: dict | None) -> tuple[str, list[str]]:
    """Tree/shrub/foliage versus rock/prop/building, with the evidence that decided it."""
    reasons = []
    if not row.get('has_drawing', True):
        return 'no-drawing', ['no drawing polygons (collision or placeholder only)']
    if row['building_placements'] and not row['generated_placements'] and not row['object_placements']:
        return 'building', ['placed only from LandblockInfo.Buildings']
    size = extents(row)
    if size:
        reasons.append(f'{size[0]:.1f} x {size[1]:.1f} x {size[2]:.1f} m, {shape(size)}')
    if shape(size) == 'tiny':
        if row.get('carries_effects'):
            reasons.append('carries lights or a physics script')
        return 'tiny-or-effect', reasons
    if sibling is not None:
        reasons.append(f"shares {sibling['shared']} with bound {sibling['model']} ({', '.join(sibling['assets'])})")
    if row.get('clipmap_surface_count'):
        reasons.append(f"{row['clipmap_surface_count']} cutout (clipmap) surface(s)")
    if sibling is not None or row.get('clipmap_surface_count'):
        return 'tree-or-foliage', reasons
    reasons.append('opaque surfaces only, no bound sibling')
    return 'rock-or-prop', reasons


def drawn_parts(row: dict) -> list[int]:
    """The part DIDs that draw; a source without per-part facts counts every part."""
    parts = [int(part, 16) for part in row.get('parts', ())]
    geometry = row.get('part_geometry')
    if not geometry or len(geometry) != len(parts):
        return parts
    return [part for part, facts in zip(parts, geometry) if facts and facts.get('drawing')]


def same_material(row: dict, other: dict) -> bool:
    """Same look on the same faces: the material fingerprint covers each drawn face's
    corner UVs and its Surface's whole render state (flags, colour, palette,
    translucency, luminosity, diffuse and resolved images). Shared images or Surface
    DIDs alone are not enough: a Surface can draw them translucent, or on other faces."""
    return bool(row.get('material_hash')) and row.get('material_hash') == other.get('material_hash')


def replacement(row: dict, bound: dict[int, list[str]],
                roles: dict[int, str] | None = None) -> tuple[str, list[str], list[str]]:
    """Category (replaced, partial or unreplaced), the bundle slugs or `authored-prop:<Role>`
    sources that replace it, and the drawn part DIDs nothing covers.

    A model with an authored-prop role of its own is replaced wherever it is placed. A
    Setup with no role of its own splits into its parts when two or more of them have
    roles' kits (UAcAuthoredCompositeComponent), but only on a placement drawn by its own
    mesh: an instanced batch of generated scenery cannot hide one copy's merged mesh, so
    a Setup that still has generated placements is at best partial through its parts' roles."""
    roles = roles or {}
    did = _did(row)
    if did in bound:
        return 'replaced', bound[did], []
    if did in roles:
        instanced_gap = roles[did] in NATIVE_WHEN_INSTANCED_ROLES and int(row['generated_placements'])
        return ('partial' if instanced_gap else 'replaced'), [f'authored-prop:{roles[did]}'], []
    if row['kind'] != 'setup':
        return 'unreplaced', [], [row['model']]
    all_parts = [int(part, 16) for part in row.get('parts', ())]
    composite = len(all_parts) >= 2 and any(part in roles for part in all_parts)
    parts = drawn_parts(row)

    def source(part: int) -> list[str]:
        if part in bound:
            return bound[part]
        return [f'authored-prop:{roles[part]}'] if composite and part in roles else []
    covered = [part for part in parts if source(part)]
    missing = [f'0x{part:08X}' for part in parts if not source(part)]
    assets = sorted({slug for part in covered for slug in source(part)})
    if parts and not missing:
        instanced_gap = int(row['generated_placements']) and any(part not in bound for part in covered)
        return ('partial' if instanced_gap else 'replaced'), assets, []
    return ('partial' if covered else 'unreplaced'), assets, missing


def exact_fits(row: dict, replaced_rows: list[dict], assets: dict[str, list[str]]) -> list[dict]:
    """Replaced models with the same composed vertex positions, same material first."""
    geometry = row.get('geometry_hash')
    if not geometry:
        return []
    fits = []
    for candidate in replaced_rows:
        if candidate['model'] == row['model'] or candidate.get('geometry_hash') != geometry:
            continue
        match = 'same-geometry-same-texture' if same_material(row, candidate) else \
            'same-geometry-different-material'
        fits.append(({'model': candidate['model'], 'assets': assets[candidate['model']], 'match': match},
                     (match != 'same-geometry-same-texture', -total_placements(candidate), candidate['model'])))
    return [fit for fit, _ in sorted(fits, key=lambda item: item[1])]


def audit(source: dict, bound: dict[int, list[str]], roles: dict[int, str] | None = None) -> dict:
    roles = roles or {}
    names = list(source['terrain_names'])
    rows = list(source['models'])
    status = {row['model']: replacement(row, bound, roles) for row in rows}
    replaced_rows = [row for row in rows if status[row['model']][0] == 'replaced']
    assets = {row['model']: status[row['model']][1] for row in replaced_rows}
    slugs = {_did(row): assets[row['model']] for row in replaced_rows}
    entries = []
    for row in rows:
        category, replaced_by, missing = status[row['model']]
        fits = [] if category == 'replaced' else exact_fits(row, replaced_rows, assets)
        if fits:
            category = 'binding-only' if fits[0]['match'] == 'same-geometry-same-texture' else 'material-variant'
        others = [candidate for candidate in replaced_rows if candidate['model'] != row['model']]
        sibling = None if category == 'replaced' else closest_bound_sibling(row, others, slugs)
        kind, reasons = scenery_class(row, sibling)
        if category == 'partial' and not missing:
            # Every drawn part is covered, but by a kit the runtime cannot hang on an instanced
            # batch. A generated copy with a default animation is its own skeletal component and
            # does split; the source report does not say which setups animate, so check in game.
            reasons.append('generated copies keep retail where the scenery batch is instanced '
                           '(an animated generated copy splits)')
        size = extents(row)
        entries.append({
            'model': row['model'],
            'kind': row['kind'],
            'category': category,
            'class': kind,
            'shape': shape(size),
            'reasons': reasons,
            'replaced_by': replaced_by,
            'unreplaced_parts': missing,
            'exact_fit': fits[0] if fits else None,
            'exact_fits': fits,
            'placements': total_placements(row),
            'generated_placements': row['generated_placements'],
            'building_placements': row['building_placements'],
            'object_placements': row['object_placements'],
            'landblock_count': row['landblock_count'],
            'scale_range': [row['scale_min'], row['scale_max']],
            'extent_m': None if size is None else [round(value, 2) for value in size],
            'dominant_terrains': dominant_terrains(row, names),
            'surface_texture_ids': row.get('surface_texture_ids', []),
            'texture_ids': row.get('texture_ids', []),
            'part_count': row.get('part_count', 0),
            'collision_cylinders': row.get('collision_cylinders', []),
            'collision_spheres': row.get('collision_spheres', []),
            'closest_bound_sibling': sibling,
            'read_error': row.get('read_error'),
        })
    entries.sort(key=lambda entry: (CATEGORY_ORDER[entry['category']], CLASS_ORDER[entry['class']],
                                    -entry['placements'], entry['model']))
    placed = {_did(row) for row in rows} | {int(part, 16) for row in rows for part in row.get('parts', ())}
    return {
        'schema': REPORT_SCHEMA,
        'source_schema': source['schema'],
        'landblock_count': source['landblock_count'],
        'bound_world_art_models': len(bound),
        'authored_prop_models': len(roles),
        'bound_models_without_outdoor_placements': sorted(f'0x{did:08X}' for did in bound if did not in placed),
        'category_counts': {category: sum(1 for entry in entries if entry['category'] == category)
                            for category in CATEGORY_ORDER},
        'class_counts': {kind: sum(1 for entry in entries
                                   if entry['class'] == kind and entry['category'] != 'replaced')
                         for kind in CLASS_ORDER},
        'models': entries,
    }


def markdown(report: dict, top: int) -> str:
    lines = ['# Unreplaced outdoor scenery', '',
             f"Outdoor models by replacement category, from {report['landblock_count']} landblocks against "
             f"{report['bound_world_art_models']} World Art (Remastered) Setup and GfxObj bindings and "
             f"{report.get('authored_prop_models', 0)} authored-prop model roles. "
             'Regenerate with `tools/world_art/audit_unreplaced_scenery.py`.', '']
    lines.append('| Category | Models |')
    lines.append('|---|---:|')
    for category, count in report['category_counts'].items():
        lines.append(f'| {category} | {count} |')
    lines.append('')
    lines.append(f'## Top {top} not yet replaced (cheapest first, then trees and foliage, then placements)')
    lines.append('')
    lines.append('| Model | Kind | Category | Class | Shape | Placements | Blocks | Scale | Extent (m) | Terrain | '
                 'Exact fit | Closest bound sibling |')
    lines.append('|---|---|---|---|---|---:|---:|---|---|---|---|---|')
    pending = [entry for entry in report['models'] if entry['category'] != 'replaced']
    for entry in pending[:top]:
        low, high = entry['scale_range']
        scale = f'{low:.2f}' if low == high else f'{low:.2f}-{high:.2f}'
        extent = 'n/a' if entry['extent_m'] is None else ' x '.join(f'{value:.1f}' for value in entry['extent_m'])
        terrain = ', '.join(f"{item['terrain']} {item['share']:.0%}" for item in entry['dominant_terrains']) or 'n/a'
        fit = entry['exact_fit']
        fit_text = 'none' if fit is None else f"`{fit['model']}` {', '.join(fit['assets'])} ({fit['match']})"
        sibling = entry['closest_bound_sibling']
        sibling_text = 'none' if sibling is None else (
            f"`{sibling['model']}` {', '.join(sibling['assets'])} ({sibling['shared']})")
        lines.append(f"| `{entry['model']}` | {entry['kind']} | {entry['category']} | {entry['class']} | "
                     f"{entry['shape']} | {entry['placements']} | "
                     f"{entry['landblock_count']} | {scale} | {extent} | {terrain} | {fit_text} | {sibling_text} |")
    lines.append('')
    if report['bound_models_without_outdoor_placements']:
        lines.append('Bound models the outdoor world never places: '
                     + ', '.join(f'`{did}`' for did in report['bound_models_without_outdoor_placements']) + '.')
        lines.append('')
    return '\n'.join(lines)


def write_report(report: dict, out_dir: Path, top: int) -> tuple[Path, Path]:
    from ue.Tools.manifest_io import write_json_atomic
    out_dir.mkdir(parents=True, exist_ok=True)
    json_path = out_dir / 'unreplaced_scenery.json'
    md_path = out_dir / 'unreplaced_scenery.md'
    write_json_atomic(str(json_path), report, indent=2, sort_keys=True, trailing_newline=True)
    md_path.write_text(markdown(report, top), encoding='ascii', newline='\n')
    return json_path, md_path


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('--source', type=Path, default=ROOT / 'out/scenery_audit/scenery_audit_source.json',
                        help='scenery_audit_source.json from datpipe export-scenery-audit')
    parser.add_argument('--catalog', type=Path, default=DEFAULT_CATALOG,
                        help='rendition_catalog.bin whose World Art bindings count as replaced')
    parser.add_argument('--policy', type=Path, default=prop_rank.POLICY,
                        help='AcAuthoredPropPolicy.h whose model-ID roles count as replaced')
    parser.add_argument('--out', type=Path, default=None, help='output directory (default: beside --source)')
    parser.add_argument('--top', type=int, default=40, help='rows in the Markdown table')
    args = parser.parse_args(argv)
    report = audit(load_source(args.source), bound_world_art_models(args.catalog.read_bytes()),
                   authored_prop_roles(args.policy.read_text(encoding='utf-8')))
    json_path, md_path = write_report(report, args.out or args.source.parent, args.top)
    counts = ', '.join(f'{count} {category}' for category, count in report['category_counts'].items())
    print(f"audit-unreplaced-scenery: {len(report['models'])} models ({counts}) -> {json_path}, {md_path}")
    return 0


if __name__ == '__main__':
    sys.exit(main())

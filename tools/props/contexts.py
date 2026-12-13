"""The contexts a batch's Setups are drawn in, before anyone specs a concept (batch 24).

Retail stretches a simple model across many items: the salvage bundle's green lump is also every sealed salvage bag
(a frosty texture swap) and the snowballs (that texture again, in a white palette). A concept painted for the first
use draws all the others. So before a spec, list every weenie that draws each Setup, grouped by the texture set its
ClothingBase puts on the Setup, with the palette templates each group comes in and its names. The groups decide the
plan: one payload that palettes cleanly (one hue per recoloured region), a material per texture set
(tools/items/materials.py), or a weenie variant for a group that is another thing altogether
(tools/items/weenie_variants.py).

    py -m tools.props.pipeline contexts <manifest> [key ...]

writes out/props/<batch>-contexts.md (and .json) and prints a line per prop.
"""
import json
import subprocess
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DATPIPE = ROOT / 'datpipe' / 'bin' / 'Release' / 'net10.0-windows' / 'datpipe.exe'
OWN = 'own'
# Names listed per group, most common first.
NAMES = 12


def texture_set(changes):
    """datpipe item-texture-changes' changes as a hashable set, OWN when nothing changes."""
    pairs = tuple(sorted((f"0x{change['old']:08X}", f"0x{change['new']:08X}") for change in changes
                         if change['old'] != change['new']))
    return pairs or OWN


def groups(weenies, setup, changes_for):
    """The weenies drawing setup (an int) grouped by the texture set they draw it in, most weenies first: [{'textures'
    (OWN or ((old, new), ...)), 'clothing_bases', 'wcids', 'names' [(name, count)], 'palettes' [(template, count)],
    'unpaletted'}]. changes_for(clothing_base) gives datpipe's texture changes for setup, or None when it cannot
    tell (the group's textures are then 'unknown')."""
    by_set = defaultdict(list)
    known = {}
    for weenie in weenies:
        if weenie.get('setup') != setup:
            continue
        base = weenie.get('clothing_base')
        if base and base not in known:
            changes = changes_for(base)
            known[base] = 'unknown' if changes is None else texture_set(changes)
        by_set[known[base] if base else OWN].append(weenie)
    result = []
    for textures, members in by_set.items():
        result.append({
            'textures': textures,
            'clothing_bases': sorted({f"0x{weenie['clothing_base']:08X}" for weenie in members
                                      if weenie.get('clothing_base')}),
            'wcids': sorted(weenie['wcid'] for weenie in members),
            'names': Counter(weenie.get('name') or weenie['classname'] for weenie in members).most_common(),
            'palettes': Counter(weenie['palette_template'] for weenie in members
                                if weenie.get('palette_template')).most_common(),
            'unpaletted': sum(1 for weenie in members if not weenie.get('palette_template')),
        })
    return sorted(result, key=lambda group: (-len(group['wcids']), str(group['textures'])))


def advice(found):
    """A one-line reading of a Setup's groups for the spec: what the payload plan has to cover."""
    if not found:
        return 'no weenie draws it: a placed prop only'
    sets = len(found)
    palettes = {template for group in found for template, _ in group['palettes']}
    parts = []
    if sets > 1:
        parts.append(f'{sets} texture sets: a material each, or a weenie variant for a set that is another thing')
    if palettes:
        parts.append(f'{len(palettes)} palettes: paint each recoloured region one hue, detail in brightness only; '
                     'check in the item studio (view=regions, two or three palette=N)')
    return '; '.join(parts) or 'one look: one payload'


def datpipe_changes(setup, run=subprocess.run):
    """changes_for for groups(): datpipe item-texture-changes for a ClothingBase on setup, None when it refuses."""
    def changes_for(clothing_base):
        result = run([str(DATPIPE), '--dat', str(ROOT / 'dat'), 'item-texture-changes', f'0x{clothing_base:08X}',
                      f'0x{setup:08X}'], capture_output=True, text=True)
        if result.returncode != 0:
            return None
        return json.loads(result.stdout).get('texture_changes', [])
    return changes_for


def markdown(batch, surveyed):
    """The survey as markdown: per prop its advice and a row per group. surveyed is [(prop, groups)]."""
    lines = [f'# {batch}: the contexts each Setup is drawn in', '',
             'Groups by the texture set a weenie\'s ClothingBase puts on the Setup; `own` is its own textures. '
             'Retail look of a group: `py -m tools.items.pipeline refs <setup>@<name> --wcid <one of its weenies>`.',
             '']
    for prop, found in surveyed:
        total = sum(len(group['wcids']) for group in found)
        lines += [f"## {prop['key']} {prop['setup']} ({total} weenies)", '', advice(found), '']
        if not found:
            continue
        lines += ['| textures | weenies | palettes | unpaletted | names |', '|---|---|---|---|---|']
        for group in found:
            textures = group['textures'] if isinstance(group['textures'], str) else \
                ', '.join(f'{old}->{new}' for old, new in group['textures'])
            if group['clothing_bases']:
                textures += f" (via {', '.join(group['clothing_bases'])})"
            palettes = ', '.join(f'{template} x{count}' for template, count in group['palettes']) or '-'
            names = '; '.join(f'{name} x{count}' if count > 1 else name for name, count in group['names'][:NAMES])
            if len(group['names']) > NAMES:
                names += f'; +{len(group["names"]) - NAMES} more'
            lines.append(f"| {textures} | {len(group['wcids'])} | {palettes} | {group['unpaletted']} | {names} |")
        lines.append('')
    return '\n'.join(lines)

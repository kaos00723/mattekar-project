"""Weenie variants: one retail Setup drawn as unrelated things (ADR 0045).

Retail stretches a simple model across many items with palettes and texture changes: the salvage bundle's green lump
(0x020006FF) is also every sealed salvage bag, the snowballs and the iceballs. A payload painted for the bundle draws
the snowball as a recoloured sack, and no palette turns one into the other. So a row can list payloads per weenie
class: an object of a listed weenie draws its variant's payload, whatever its palette or texture set, ahead of the
Setup's materials and its own payload; a ``retail`` entry keeps its weenies Classic (a summoning gem the bundle's
lump stands in for). Each variant is an item key ``<setup>@<variant>`` worked through the pipeline like a material,
in its own work folder, and registered with ``pipeline payload <setup>@<variant> <slug> --weenies 5762,7701``:

    {"setup_id": "0x020006FF", "directory": "salvage-bundle", "weenies": [
        {"directory": "snowball", "wcids": [5762, 7701], "batch": "props-batch-24"},
        {"retail": true, "wcids": [49431]}]}

AcItemReplacement::ReadWeenieVariants reads the same rules: a variant's directory is no other payload's, and a weenie
is in at most one entry. Entries stay sorted, variants by directory and the retail entry last.
"""


def parse_wcids(text):
    """'5762,7701' as sorted unique weenie class ids. ValueError when one is not a positive integer or none is given."""
    wcids = set()
    for part in str(text).split(','):
        part = part.strip()
        if not part.isdigit() or int(part) < 1 or int(part) > 0xFFFFFFFF:
            raise ValueError(f'{part!r} is not a weenie class id')
        wcids.add(int(part))
    return sorted(wcids)


def directories(row):
    """The payload directories a row's weenie variants name (a retail entry names none)."""
    return {entry['directory'] for entry in row.get('weenies', []) if 'directory' in entry}


def _sorted(entries):
    return sorted(entries, key=lambda entry: (entry.get('retail', False), entry.get('directory', '')))


def _claim(row, wcids, keep):
    """row's entries with wcids moved out of every entry keep() does not hold on to; an entry left with none drops."""
    claimed = set(wcids)
    entries = []
    for entry in row.get('weenies', []):
        if keep(entry):
            continue
        rest = [wcid for wcid in entry['wcids'] if wcid not in claimed]
        if rest:
            entries.append({**entry, 'wcids': rest})
    return entries


def with_variant(row, slug, wcids, batch):
    """row (the Setup's own registration) with variant slug drawn for wcids: it replaces the variant of the same
    directory, and takes those weenies from any other entry. ValueError for the row's own directory, a material's, or
    no weenies."""
    if not wcids:
        raise ValueError('a variant draws at least one weenie')
    if slug == row['directory'] or slug in {material['directory'] for material in row.get('materials', [])}:
        raise ValueError(f'{slug} is already a payload of {row["setup_id"]}; a variant needs its own')
    entry = {'directory': slug, 'wcids': sorted(set(wcids))}
    if batch:
        entry['batch'] = batch
    entries = _claim(row, wcids, lambda other: other.get('directory') == slug)
    return {**row, 'weenies': _sorted(entries + [entry])}


def with_retail(row, wcids):
    """row with wcids kept Classic: the one retail entry gains them, and every variant gives them up."""
    if not wcids:
        raise ValueError('name at least one weenie to keep Classic')
    retail = next((entry['wcids'] for entry in row.get('weenies', []) if entry.get('retail')), [])
    entries = _claim(row, wcids, lambda other: other.get('retail', False))
    return {**row, 'weenies': _sorted(entries + [{'retail': True, 'wcids': sorted(set(retail) | set(wcids))}])}

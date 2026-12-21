"""Rank connected room layouts in a dungeon coverage run, without changing its rows or Atlas.

    py -m tools.world_art.dungeon_rooms out/dungeon-coverage/<run>
    py -m tools.world_art.dungeon_rooms out/dungeon-coverage/<run> --check 10

Only --check and --check-layout need Play in Editor. See docs/dungeon-coverage-audit.md.
"""
from __future__ import annotations

import argparse
import json
import math
from collections import Counter, defaultdict
from dataclasses import dataclass
from html import escape
from pathlib import Path

from tools.world_art import audit_dungeon_coverage as audit
from tools.world_art import coverage_runs as runs
from tools.world_art import coverage_status as marks
from tools.world_art import dungeon_atlas as atlas
from tools.world_art import envcell_profile as profile


def connected_rooms(targets, cells, frames, boxes, patches, portals):
    """Follow open bays in either direction. Empty intermediate cells can join floors to caps."""
    blocks = {c >> 16 for c in targets}
    remaining = set(targets)
    remaining.update(c for c, (shape, _) in cells.items() if c >> 16 in blocks and not patches.get(shape))
    links = defaultdict(set)
    for cell in remaining:
        for polygon, other in portals.get(cell, ()):
            if other in remaining and audit.room_join(cell, polygon, other, cells, frames, boxes):
                links[cell].add(other)
                links[other].add(cell)
    for cell in sorted(targets):
        if cell not in remaining:
            continue
        remaining.remove(cell)
        room = [cell]
        for member in room:
            for other in links[member]:
                if other in remaining:
                    room.append(other)
                    remaining.remove(other)
        yield tuple(sorted(room))


def heading(rotation):
    x, y, _ = atlas.rotate(rotation, (1, 0, 0))
    return math.atan2(y, x)


def layout_key(room, families, frames, portals):
    """Compare placements in a tile's local frame. Every copy can choose the same anchor,
    even when the least frequent tile occurs more than once. Preserve handedness and rise.
    """
    members = set(room)
    counts = Counter(families[c] for c in room)
    anchor = min(counts, key=lambda key: (counts[key], key))
    angles = {c: heading(frames[c][1]) for c in room}
    # A single polygon can lead to both halves of a split neighbor. The extra
    # destination distinguishes probe contexts but adds no opening to this room.
    openings = {c: tuple(sorted({(poly, other in members) for poly, other in portals.get(c, ())})) for c in room}

    def relative_to(origin):
        (ox, oy, oz), _ = frames[origin]
        angle = angles[origin]
        co, si = math.cos(angle), math.sin(angle)
        result = []
        for cell in room:
            (x, y, z), _ = frames[cell]
            dx, dy = x - ox, y - oy
            # Centimetres and tenths of a degree absorb export float noise.
            pose = (round(100 * (dx * co + dy * si)), round(100 * (dy * co - dx * si)),
                    round(100 * (z - oz)), round(math.degrees(angles[cell] - angle) * 10) % 3600)
            result.append((pose, families[cell], openings[cell]))
        return tuple(sorted(result))

    return min(relative_to(c) for c in room if families[c] == anchor)


@dataclass(frozen=True)
class Finding:
    kind: str
    floor: float = 0
    dark: bool = False
    direct: bool = False
    context: str = ""


def finding(row, standable, direct=False, context=""):
    """Only a native or uncovered floor adds work area. A partial roof above it does not."""
    if not row or row["architecture"] in marks.UNMEASURED:
        return Finding("unknown", context=context)
    kind = row["architecture"]
    floor = 0
    if standable and (kind == "native" or (kind == "partial" and "floor" in row["uncovered"])):
        surfaces = dict(item.split("=") for item in row.get("surfaces", "").split(";") if item)
        covered, total = map(float, surfaces.get("floor", "0/0").split("/"))
        floor = max(0, total - covered)
    return Finding(kind, floor, row["lighting"].startswith("dark"), direct, context)


def evidence(groups, finishes, roles, rows, statuses, standable, direct):
    """Map each matching context back to all its placements. An explicit recheck is cell-local."""
    families, findings = {}, {}
    for family, contexts in groups.items():
        for context, members in contexts.items():
            if audit.scope(family, context, finishes, roles) != "in set":
                continue
            key = runs.probe_key(family, context)
            sample = rows.get(key)
            for c in members:
                families[c] = family
                row = direct.get(c, sample)
                if marks.is_closed(marks.review(statuses.get(key), row or {"architecture": "not probed"})):
                    findings[c] = Finding("closed", context=key)
                else:
                    findings[c] = finding(row, family[0] in standable, c in direct, key)
    return families, findings


def earthen_routes(rooms, cells, portals, *, include_level=False, junctions=False):
    """Trace flights, all passage runs, or groups of directly linked junctions.

    Open bays have already joined each tile's panels. Keep approaches
    separate from junctions so branches never claim the same tile.
    """
    grade = 0x12A
    profiles = {0x126, 0x183} if junctions else {grade, 0x125, 0x128, 0x129, 0x17F, 0x41C}
    pieces = {room[0]: room for room in rooms if all(cells[c][0] >> 16 in profiles for c in room)}
    owner = {c: key for key, piece in pieces.items() for c in piece}
    links = {}
    for key, piece in pieces.items():
        # Both halves of a split doorway can face the same opening.
        exits = {(c, poly, other) for c in piece for poly, other in portals.get(c, ())
                 if owner.get(other) != key}
        branching = len({(c, poly) for c, poly, _ in exits}) >= 3
        neighbours = {owner[other] for _, _, other in exits if other in owner}
        if branching == junctions and (junctions or len(neighbours) <= 2):
            links[key] = neighbours
    remaining = set(links)
    for key in sorted(links):
        if key not in remaining:
            continue
        remaining.remove(key)
        run = [key]
        for node in run:
            for other in links[node]:
                if other in remaining and node in links[other]:
                    remaining.remove(other)
                    run.append(other)
        if len(run) > 1 and (junctions or include_level or
                             any(cells[c][0] >> 16 == grade for node in run for c in pieces[node])):
            yield tuple(sorted(c for node in run for c in pieces[node]))


def layouts(families, cells, frames, boxes, patches, portals, *, climbs=False, passages=False, junctions=False):
    result = defaultdict(list)
    rooms = connected_rooms(families, cells, frames, boxes, patches, portals)
    if climbs or passages or junctions:
        rooms = earthen_routes(rooms, cells, portals, include_level=passages, junctions=junctions)
    for room in rooms:
        # Include undrawn connecting tiles in the geometry, never as survey gaps.
        identities = {c: families.get(c, (cells[c][0], ())) for c in room}
        result[layout_key(room, identities, frames, portals)].append(tuple(c for c in room if c in families))
    return list(result.values())


def gap(room, findings):
    return sum(findings[c].floor for c in room)


def ranked(layouts, findings):
    def priority(copies):
        areas = [gap(room, findings) for room in copies]
        return -sum(areas), -sum(area > 0 for area in areas), copies[0][0]
    return sorted(layouts, key=priority)


def samples(copies, findings, families, stops):
    """Check different copies first, then different floor pieces within a large room."""
    candidates = {c: i for i, room in enumerate(copies) for c in room
                  if findings[c].floor and not findings[c].direct}
    rooms, tiles, contexts = set(), set(), set()
    for _ in range(min(3, len(candidates))):
        best = min(candidates, key=lambda c: (candidates[c] in rooms, families[c] in tiles,
                                              findings[c].context in contexts, c not in stops, -findings[c].floor, c))
        rooms.add(candidates.pop(best))
        tiles.add(families[best])
        contexts.add(findings[best].context)
        yield best


def targets(ordered, findings, families, stops, top, anchors, *, passages=False):
    """Passage anchors check whole runs for lighting. Other anchors select floor gaps."""
    missing = anchors - findings.keys()
    if missing:
        raise ValueError(f"Outside the set: {', '.join(map(audit.hex_id, sorted(missing)))}")
    if passages:
        outside = anchors.difference(c for copies in ordered for room in copies for c in room)
        if outside:
            raise ValueError(f"Outside an Earthen passage or junction group in this view: {', '.join(map(audit.hex_id, sorted(outside)))}")
    for rank, copies in enumerate(ordered, 1):
        if anchors and any(not anchors.isdisjoint(room) for room in copies):
            yield from (c for room in copies for c in room
                        if (findings[c].floor or passages) and not findings[c].direct and findings[c].kind != "closed")
        elif rank <= top:
            yield from samples(copies, findings, families, stops)


def atlas_numbers(report):
    if not atlas.ATLAS.exists():
        return {}
    data = json.loads(atlas.ATLAS.read_text(encoding="utf-8"))
    if Path(data["report"]).resolve() != report.resolve():
        return {}
    return {int(stop["cell"], 16): i for i, stop in enumerate(data["stops"], 1)
            if not stop["outcome"].startswith("server")}


def read_measurements(report, paths, cells, current):
    # A resumed run keeps its original run.json. Use each probe's own stamp
    # so rebuilt rows count and carried rows cannot hide a new gap.
    samples = [r for r in atlas.read_csv(report / "cells.csv") if r["architecture"] not in marks.UNMEASURED]
    rows = {r["probe_key"]: r for r in samples if r.get("stamp") == current}
    stale = sum(r.get("stamp") != current for r in samples)
    direct = {}
    for path in paths:
        for row in atlas.read_csv(path):
            if row.get("stamp") != current:
                raise ValueError(f"{path}: stale or unstamped checks. Omit this --direct file and recheck in PIE.")
            cell = int(row["cell"], 16)
            if cell not in cells or int(row["shape"], 16) != cells[cell][0]:
                raise ValueError(f"{path}: shape mismatch at {cell:08X}")
            direct[cell] = row
    if stale:
        message = f"Ignoring {stale} stale or unstamped probes. Refresh with audit_dungeon_coverage --from {report}."
        if not rows and not direct:
            raise ValueError(message)
        print(message)
    return rows, direct


def check(candidates, cells, frames, portals, current):
    probes = [(None, None, c) for c in candidates]
    neighbours = audit.probe_neighbours(probes, cells, frames, portals)
    for start in range(0, len(probes), audit.CHUNK):
        rows = audit.request_native(probes[start:start + audit.CHUNK], neighbours)
        for cell, raw in rows.items():
            yield dict(cell=audit.hex_id(cell), shape=audit.hex_id(cells[cell][0]), stamp=current, **audit.measured(raw),
                       surfaces=raw.get("surfaces", ""))


def describe(members, findings, stops):
    counts = Counter(findings[c].kind for c in members)
    gaps = [c for c in members if findings[c].floor]
    example = min(gaps or members, key=lambda c: (c not in stops, not findings[c].direct, -findings[c].floor, c))
    return dict(cell=audit.hex_id(example), atlas=stops.get(example, ""), cells=len(members),
                gap_m2=round(gap(members, findings), 1), gap_cells=len(gaps),
                checked=sum(findings[c].direct for c in members),
                checked_gaps=sum(findings[c].direct for c in gaps),
                native=counts["native"], partial=counts["partial"], unknown=counts["unknown"],
                dark=sum(findings[c].dark for c in members), closed=counts["closed"])


def report_rows(ordered, findings, stops, families):
    queue, placements = [], []
    for rank, copies in enumerate(ordered, 1):
        members = [c for room in copies for c in room]
        surfaces = sorted({s for c in copies[0] for _, s in families[c][1]})
        variants = {tuple(sorted(findings[c].context for c in room)) for room in copies}
        queue.append(dict(layout=rank, copies=len(copies), affected=sum(gap(room, findings) > 0 for room in copies),
                          variants=len(variants), blocks=len({c >> 16 for c in members}),
                          **describe(members, findings, stops), finishes=" ".join(map(audit.hex_id, surfaces))))
        for room in copies:
            placements.append(dict(layout=rank, **describe(room, findings, stops),
                                   stops=" ".join(map(str, sorted(stops[c] for c in room if c in stops))),
                                   members=" ".join(map(audit.hex_id, room))))
    return queue, placements


def write_html(path, name, queue, placements):
    """A portable shortlist with the Atlas stops for each affected placement."""
    affected = defaultdict(list)
    for room in placements:
        if room["gap_cells"]:
            affected[room["layout"]].append(room)
    parts = ['''<!doctype html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Dungeon room queue</title>
<style>
*{box-sizing:border-box}body{background:#10171c;color:#ebede9;max-width:950px;padding:3%;margin:auto;
font:15px/1.5 system-ui,sans-serif;font-variant-numeric:tabular-nums}
h1{margin:0;font-size:clamp(22px,4vw,34px)}p,small{color:#b6c5cc}b{color:#f7bd83}
summary{cursor:pointer;padding:12px 6px;list-style:none}summary:hover,details[open]{background:#19262e}
summary,header{display:grid;grid-template-columns:1.4fr 1fr 1fr 1fr 1fr;align-items:center;text-align:right}
header{padding:12px 6px;color:#b6c5cc;position:sticky;top:0;background:#10171c}
details{border-top:1px solid #37454b}summary span:first-child,header span:first-child{text-align:left}
em{color:#89dfbc;font-style:normal}section{padding:0 12px 16px;overflow-wrap:anywhere}
label{margin:0 14px 0 3px}input{accent-color:#89dfbc}
#repeat:checked~details.single,#verified:checked~details.estimate{display:none}
@media(max-width:560px){body{font-size:12px}summary,header{grid-template-columns:1.5fr 1fr 1fr 1fr 1fr}}
</style><body>''', f'<small>DUNGEON COVERAGE &nbsp; / &nbsp; {escape(name)}</small>',
             f'<h1>{len(affected):,} layouts with possible floor gaps</h1>',
             f'<p>{sum(map(len, affected.values())):,} affected placements among {len(placements):,} in the set. '
             'Ranked by estimated uncovered floor area across copies. Checked counts only flagged floors '
             'confirmed by cell-level probes. Expand a row for placement details and nearby Atlas stops.</p>',
             '<input type="checkbox" id="repeat"><label for="repeat">Repeated gaps</label>'
             '<input type="checkbox" id="verified"><label for="verified">Has checked gaps</label>'
             '<header><span>Example cell</span><span>Atlas</span><span>Rooms</span>'
             '<span>Est. m&sup2;</span><span>Checked</span></header>']
    for row in queue:
        rank = row["layout"]
        if not row["affected"]:
            continue
        repeat = "single" if row["affected"] == 1 else "repeat"
        source = "checked" if row["checked_gaps"] else "estimate"
        parts.append(f'<details class="{repeat} {source}"><summary><span>+ <b>{row["cell"]}</b></span>'
                     f'<span>{row["atlas"] or "&ndash;"}</span><span>{row["affected"]}/{row["copies"]}</span>'
                     f'<span>{row["gap_m2"]:,.0f}</span><em>{row["checked_gaps"]}/{row["gap_cells"]}</em>'
                     f'</summary><section><p>Layout {rank} &middot; {row["blocks"]} landblocks &middot; '
                     f'{row["variants"]} neighboring contexts<br>Finishes &nbsp; {row["finishes"]}</p>')
        for room in affected[rank]:
            parts.append(f'<div><code>{room["cell"]}</code> &middot; {room["cells"]} cells &middot; '
                         f'{room["gap_m2"]:,.1f} m&sup2; &middot; Atlas {room["stops"] or "&ndash;"}</div>')
        parts.append("</section></details>")
    path.write_text("\n".join(parts + ["</body></html>"]), encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("report", type=Path)
    parser.add_argument("--assets", type=Path, default=profile.DEFAULT_ASSETS)
    parser.add_argument("--out", type=Path, help="default: a rooms directory under the run")
    routes = parser.add_mutually_exclusive_group()
    routes.add_argument("--earthen-climbs", action="store_true",
                        help="group full-length Earthen ramps and their approaches between junctions")
    routes.add_argument("--earthen-passages", action="store_true",
                        help="group Earthen passages between junctions, including level runs")
    routes.add_argument("--earthen-junctions", action="store_true",
                        help="group directly connected Earthen tees and crossings without their approach passages")
    parser.add_argument("--direct", type=Path, action="append", default=[], help="cell-level checks CSV, last wins")
    parser.add_argument("--check", type=int, default=0, help="sample up to three floors per top layout in PIE")
    parser.add_argument("--check-layout", type=lambda value: int(value, 16), action="append", default=[],
                        metavar="CELL", help="check floor gaps (whole passage or junction groups in those views) in every copy")
    args = parser.parse_args()
    if args.check < 0:
        parser.error("--check must be nonnegative")
    view = ("junctions" if args.earthen_junctions else "passages" if args.earthen_passages
            else "climbs" if args.earthen_climbs else "rooms")
    folder = args.out or args.report / view
    meta = runs.load_meta(args.report)
    current = runs.stamp(assets=args.assets)
    finishes = {int(s, 16) for s in meta["finishes"]}
    data = (args.assets / "landblock_envcells.bin").read_bytes()
    cells = profile.read_cells(data)
    try:
        rows, direct = read_measurements(args.report, args.direct, cells, current)
    except ValueError as error:
        parser.error(str(error))
    boxes, patches, portals = profile.read_portals((args.assets / "landblock_envcell_portals.bin").read_bytes(),
                                                  include_neighbors=True)
    frames = profile.read_cell_frames(data, cells)
    excluded = audit.excluded_rooms(meta.get("excluded_wall"), meta.get("required_walls"), cells, frames,
                                    boxes, patches, portals)
    slots = {shape: sorted({face[0] for face in faces}) for shape, faces in patches.items()}
    groups = audit.group(cells, slots, portals, finishes, excluded)
    roles = audit.slot_roles(patches)
    standable = {shape for shape, faces in patches.items() if atlas.floor_point(faces) is not None}
    statuses = marks.load(meta["set"])
    stops = atlas_numbers(args.report)
    families, findings = evidence(groups, finishes, roles, rows, statuses, standable, direct)
    ordered = ranked(layouts(families, cells, frames, boxes, patches, portals,
                             climbs=args.earthen_climbs, passages=args.earthen_passages,
                             junctions=args.earthen_junctions), findings)
    folder.mkdir(parents=True, exist_ok=True)
    if args.check or args.check_layout:
        try:
            selected = list(targets(ordered, findings, families, stops, args.check, set(args.check_layout),
                                    passages=args.earthen_passages or args.earthen_junctions))
        except ValueError as error:
            parser.error(str(error))
        print(f"Checking {len(selected)} cells in PIE", flush=True)
        for row in check(selected, cells, frames, portals, current):
            direct[int(row["cell"], 16)] = row
        _, findings = evidence(groups, finishes, roles, rows, statuses, standable, direct)
        fields = ("cell", "shape", "stamp", "architecture", "lighting", "uncovered", "surfaces")
        audit.write_csv(folder / "checks.csv", [{k: row[k] for k in fields} for row in direct.values()])
        ordered = ranked(ordered, findings)
    queue, placements = report_rows(ordered, findings, stops, families)
    audit.write_csv(folder / "layouts.csv", queue)
    audit.write_csv(folder / "rooms.csv", placements)
    write_html(folder / "queue.html", args.report.name, queue, placements)
    print(f"{len(families)} in-set cells, {len(placements)} rooms, {len(queue)} layouts, "
          f"{sum(r['gap_cells'] > 0 for r in queue)} with floor gaps -> {folder}")
    for row in queue[:10]:
        print("{layout:3}  {gap_m2:8.1f} m2  {affected:4}/{copies:<4} rooms  {cell}  atlas {atlas}".format(**row))


if __name__ == "__main__":
    main()

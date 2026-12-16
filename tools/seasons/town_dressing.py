"""Fit Spring and Autumn to the measured seats from the Winter street pass."""

from collections import Counter, defaultdict
from functools import lru_cache
import json
import math
from pathlib import Path
import zlib

from tools.seasons.winter_coverage import CAP, clear, piece, position, shell

DESTINATION = "/Game/Mattekar/Rendition/Holtburg/Fixtures/TownDressing"


def fittings(model, ornament, mount, scale, variant):
    """Spring mesh/scale and Autumn mesh/scale on this exact part-local pin.

    Scales are independent of Winter except for the varying width of court
    bays. A bracket, lamp and bow on one support count as just one seat.
    """
    x, y, z = mount
    if ornament == "SmithSwag":
        if model == "0C17":
            return "Greenwood", 1.03, "HarvestBraid", .72
        elif model == "0827":
            return "Greenwood", .94, "MarketBraid", .82
        elif model == "1124":
            return "Greenwood", 1.2, "HarvestBraid", .9
        elif model == "1130":
            return "Hawthorn", 1, "MarketBraid", .78
        else:
            return "Hawthorn", 1.24, "MarketBraid", .59
    elif ornament == "SmithWreath":
        if model in ("0827", "081C", "1161"):
            return "Hawthorn", 1.19 if model == "0827" else 1.42, "WheatBundle", 1.16
        elif model != "1130":
            return "DoorPosy", 1.19, "WheatBundle", .91
    elif ornament == "VelvetBow" and z > 3:
        # Use the high beam, never the lower pin under a wreath.
        if model == "0C17" and abs(x) == 4.2:
            return "DoorPosy", .92, "HangingCorn", 1.07
        elif model in ("0830", "0BC3", "0C1E", "0827") and abs(x) > 2.5 and z < 3.6:
            return "EaveSprig", .86, "DoorSheaf" if variant else "HangingCorn", .84
    elif ornament == "SmithLamp" and model in ("1130", "0827") and z > 3.6:
        return "DoorPosy", .8 if model == "1130" else 1.1, "DoorSheaf", 1.14
    elif ornament == "SillCandles":
        return "SillPot", .74, "SillGourds", .63
    elif ornament == "FirSwag":
        return "EaveSprig", .76, "HangingCorn", .46
    elif ornament == "HollyWreath":
        return "DoorPosy", .47, "DoorSheaf", .44

    # Sho. Stay off the gallery on the D15 and 2E64 towers. A projecting
    # roof has room for only the short rice drop on its lowest fascia.
    elif ornament == "BellCord" and model == "0D14" and abs(y) >= 4:
        return "WillowFan" if y < 0 else "WillowSpray", .68, "RiceFrieze" if abs(y) < 6 else "RiceEave", .55
    elif ornament == "BellCord" and model in ("0C87", "0D36", "0E01"):
        return "WillowSpray" if x < 0 else "WillowFan", .78, "RicePair", .74
    elif ornament == "BambooSpray" and model in ("0D36", "0D6B", "0E01"):
        return "WillowFan" if x < 0 else "WillowSpray", .79, "RicePair", .68 if z < 4 else .98
    elif ornament == "MulberryLamp" and model in ("0D15", "2E64"):
        return "WillowFan" if x < 0 else "WillowSpray", .83, "RiceEave", .81
    elif ornament == "BambooSpray" and model == "071A":
        return "WillowSpray", .31, "RiceEave", .34
    elif ornament == "PaperPendants" and model not in ("0D15", "2E64"):
        if model in ("0BFE", "0DDA", "2297", "0D36"):
            return "WillowFan" if x < 0 else "WillowSpray", .46 if z < 3 else .67, "RiceEave", .29 if z < 3 else .8
        else:
            return "WillowFan" if variant else "WillowSpray", .92, "RiceRail", .8 if z < 4 else 1.06
    elif ornament == "MulberryLamp" and model in ("09D4", "0DDA", "2297", "0D36", "0E01"):
        return "WillowSpray" if variant else "WillowFan", .55, "RiceEave", .49 if z < 3 else .72

    # Gharu'ndim. Use the two ties on the sides of the tents, never
    # the sloping entrance. Potted poppies sit on the projecting balcony.
    elif ornament == "TentGarland":
        return "PoppySpray" if variant else "PoppyBundle", .36, "AwningDates", .25
    elif ornament == "CitrusSwag" and model != "0E40":
        return "PoppyBundle" if variant else "PoppySpray", .91, "AmberDates" if variant else "MadderDates", .8
    elif ornament == "SaffronKnot":
        if model == "0E40" and y < 0:
            return "PoppyPot", 1.12, "AmberDates" if y < -5 else "MadderDates", 1.04
        elif model == "0E3B":
            return "PoppySpray" if x < -5 else "PoppyBundle", .94, "AmberDates" if x < -5 else "MadderDates", 1.02
        elif model == "0E40":
            return "PoppySpray" if x < 4 else "PoppyBundle", .7, "AwningDates", .8
    elif ornament == "BrassLight" and model == "0E3B":
        return "PoppyBundle" if x < 0 else "PoppySpray", 1.01, "AmberDates" if x < 0 else "MadderDates", 1.13
    elif ornament == "WovenTie":
        return "PoppySpray", .44, "AwningDates", .49

    # Viamont. Blue cloth on a single pin alternates with the wide
    # two-pin garlands. Do not put a long drop above a low gallery.
    elif ornament in ("CourtEave", "CourtSwag"):
        width = scale if ornament == "CourtEave" else 1.73
        clearance = {"3623": .44, "3624": .98, "22A2": .46, "0DFF": .88, "3646": .56, "229E": 1.19}
        bloom = {"3646": .69, "3623": .69, "3624": .92, "229E": 1.05, "3AAE": 1.16}
        return "CourtBloom", bloom.get(model, width), "CourtStores", min(width, clearance.get(model, round((z-2.27)/1.19, 2)))
    elif ornament == "CourtLamp" and model != "3623":
        if model == "3646":
            return "CourtPosy", .65, "CourtSheaf", .86
        return "CourtPosy", min(1.3, scale), "CourtSheaf", min(scale, round((z-2.21)/.9, 2))
    elif ornament == "CourtClasp" and model in ("3623", "229E", "3624", "229B", "0DFF", "0E4D", "1106"):
        return "CourtPosy", .68, "CourtSheaf", .76


@lru_cache(maxsize=None)
def dimensions(season, name):
    # Read the actual span and drop of the seasonal replacement. Winter
    # ornaments can have a very different silhouette at the same mount.
    path = Path("ue/SourceArt/Mattekar/Rendition") / (season.title() + "Dressing")
    vertices = json.loads((path / (name + ".mesh.json")).read_bytes())["vertices"]
    return (max(abs(x) for x, _, _ in vertices) / 100,
            min(z for _, _, z in vertices) / 100, max(z for _, _, z in vertices) / 100)


def envelope(row):
    x, y, z = row["mount"]
    width, bottom, top = dimensions(row["season"], piece(row))
    scale = row.get("scale", 1)
    return x, y, width*scale, z+bottom*scale, z+top*scale


def overlaps(box, other):
    x, y, radius, low, high = box
    a, b, span, bottom, top = other
    return (low < top+.06 and high > bottom-.06 and math.hypot(x-a, y-b) < radius+span+.06)


def fits_doorways(building, row):
    x, y, _ = position(building, row["mount"])
    _, _, radius, low, high = envelope(row)
    for door in building["portals"]:
        if door.get("height_m", 0) < 1.8 or not door.get("outward"):
            continue
        dx, dy = x-door["center"][0], y-door["center"][1]
        nx, ny = door["outward"]
        if (abs(dx*nx + dy*ny) < .65 and abs(dx*ny - dy*nx) < door["width_m"]/2 + radius + .08
                and door["bottom_z_m"] < building["pos"][2]+high
                and building["pos"][2]+low < door["bottom_z_m"]+door["height_m"]+.08):
            return False
    return True


def key(row):
    host = row["host"]
    return row["landblock"], host["model"], tuple(host["at"])


def choices(row, building):
    """Keep the part and rotation of the measured host, including odd-angle shops."""
    word, model, at = key(row)
    identity = building["placement_id"] if building else at
    variant = zlib.crc32(f"{word}/{identity}".encode("ascii")) % 2
    mount = row["mount"]
    seat = fittings(model[-4:], piece(row), mount, row.get("scale", 1), variant)
    if not seat:
        return
    if piece(row) == "VelvetBow" and model.endswith("0C17"):
        # Winter's bows sit forward on brackets. Pin both sides to the
        # beam itself and move the flowers in from the sloping roof edge.
        mount = [math.copysign(3.58, mount[0]), 11.045 if mount[1] > 0 else -10.045, mount[2]]
    seats = [(mount, seat)]
    if model.endswith("082E") and piece(row) == "SmithWreath":
        # Same part as the hand-fitted Aluvian flower box.
        seats.append(([-.05, -5.67, 3.88], ("SillPot", 1.07, "SillGourds", 1.07)))
    for point, pair in seats:
        for season, (name, scale) in (("spring", pair[:2]), ("autumn", pair[2:])):
            mesh = f"{DESTINATION}/{season.title()}/SM_{name}.SM_{name}"
            yield dict(season=season, dissolve=True, town=row["town"], landblock=word,
                       host=row["host"], mount=point, heading_deg=row.get("heading_deg", 0),
                       scale=scale, meshes=[mesh])


def arrangements(candidates):
    # Keep the inn's gable and flanking ties together, and pair opposite
    # ends of a Sho smithy beam even when a town has one slot left.
    grouped = defaultdict(list)
    for i, row in enumerate(candidates):
        model = row["host"]["model"][-4:]
        if model == "0C17" and piece(row) not in ("Greenwood", "HarvestBraid"):
            group = key(row)
        elif model == "0D14":
            group = key(row), abs(row["mount"][1])
        else:
            group = i
        grouped[group].append(row)
    return list(grouped.values())


def generate(rows, blocks, index):
    counts = Counter()
    occupied = defaultdict(list)
    used = Counter()
    options = defaultdict(list)
    for row in rows:
        season = row.get("season", "winter")
        counts[season, row.get("town")] += 1
        if season in ("spring", "autumn"):
            if row.get("dissolve"):
                occupied[season, key(row)].append(envelope(row))
            used[season, row["landblock"]] += 1
        if season != "winter" or "host" not in row or not row.get("town"):
            continue
        word, model, _ = key(row)
        building = shell(row, blocks[word]["buildings"]) if model.startswith("0x01") else None
        for choice in choices(row, building):
            if building and (not clear(building, choice, index.get(int(word, 16), ()))
                             or not fits_doorways(building, choice)):
                continue
            options[choice["season"], row["town"]].append(choice)

    # Spread over different buildings first. A hand fit already counts
    # toward the town target and reserves its part of the facade.
    added = []
    for (season, town), candidates in sorted(options.items()):
        remaining = (counts["winter", town]+1)//2 - counts[season, town]
        groups = arrangements(candidates)
        while groups and remaining > 0:
            next_round = []
            seen = set()
            for group in groups:
                row = group[0]
                word = row["landblock"]
                host = key(row)
                seats = occupied[season, host]
                boxes = [envelope(r) for r in group]
                if len(group) > remaining or used[season, word]+len(group) > CAP:
                    continue
                if any(overlaps(box, p) for box in boxes for p in seats):
                    continue
                if host in seen:
                    next_round.append(group)
                    continue
                seen.add(host)
                seats.extend(boxes)
                added.extend(group)
                used[season, word] += len(group)
                remaining -= len(group)
                if remaining <= 0:
                    break
            groups = next_round
    return added

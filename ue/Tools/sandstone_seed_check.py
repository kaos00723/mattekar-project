"""Check rendered sandstone variation seeds against their native placements (#8945).

AcSandstoneVariation seeds every streamed or mirrored sandstone copy from its native
AC placement (landblock offset plus landblock-local metres, summed in double), never
from the transform it is presented at: a road-lifted copy or a float-precision
presentation sum renders a centimetre or more away but keeps the native seed. So the
verifier reads the native placements from the streamer's own exports
(landblock_objects.bin, landblock_scenery.bin) and checks each rendered seed against the
placement beneath it.

EnvCell statics (a building room or a cellar under the landblock) carry no seed: the
cell streamer never binds the channel, and their custom primitive data holds only the
interior ambient. They are identified positively from landblock_envcells.bin, so a
static that has no seed and matches no cell static is still reported as a missing
binding. No unreal import: the editor script feeds this the components it read.
"""
from __future__ import annotations

import hashlib
import math
import struct
from dataclasses import dataclass, field
from pathlib import Path

LANDBLOCK_CM = 19200.0
# Horizontal reach from a rendered copy to its native placement: float32 presentation
# sums resolve 0.2-0.4 cm across the world.
HORIZONTAL_TOLERANCE_CM = 2.0
# A copy renders at most this far below its native placement (rounding), and at most the
# road-paving rise above it.
BELOW_TOLERANCE_CM = 2.0


def round_half_even(value: float) -> int:
    return int(round(value))


def placement_seed(identity: int, absolute_cm) -> int:
    """AcSandstoneVariation::PlacementSeed: BLAKE2s-32 of the identity and the three
    rounded centimetre coordinates, low 16 bits."""
    message = struct.pack('<I3q', identity, *(round_half_even(value) for value in absolute_cm))
    return int.from_bytes(hashlib.blake2s(message, digest_size=4).digest(), 'little') & 0xffff


def native_centimetres(landblock: int, local_m) -> tuple[float, float, float]:
    """AcSandstoneVariation::NativeAbsoluteCentimetres, in double: AC x east, y north,
    z up, to UE (x, -y, z) centimetres with no world origin."""
    x, y, z = (float(value) for value in local_m)
    return (((landblock >> 8) & 0xFF) * 192.0 + x) * 100.0, \
        -(((landblock & 0xFF) * 192.0 + y) * 100.0), z * 100.0


def landblock_of(absolute_cm) -> int:
    return (int(math.floor(absolute_cm[0] / LANDBLOCK_CM)) << 8) | int(math.floor(-absolute_cm[1] / LANDBLOCK_CM))


def landblocks_near(points) -> set[int]:
    """Every landblock a native placement of these rendered points can be in: a placement
    within a presentation offset of an edge renders in the neighbouring block."""
    blocks = set()
    for point in points:
        block = landblock_of(point)
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                x, y = (block >> 8) + dx, (block & 0xFF) + dy
                if 0 <= x <= 0xFF and 0 <= y <= 0xFF:
                    blocks.add((x << 8) | y)
    return blocks


def _acpl_records(path: Path, landblocks: set[int]):
    data = path.read_bytes()
    magic, version, count = struct.unpack_from('<4sII', data)
    if magic != b'ACPL' or version != 2:
        raise ValueError(f'{path.name}: not an ACPL v2 placement export')
    for index in range(count):
        word, size, offset = struct.unpack_from('<HIQ', data, 12 + 14 * index)
        if word not in landblocks:
            continue
        for record in range(size):
            _, model, x, y, z, *_ = struct.unpack_from('<II8f', data, offset + 40 * record)
            yield word, model, (x, y, z)


def _envcell_statics(path: Path, landblocks: set[int]):
    data = path.read_bytes()
    magic, version, count = struct.unpack_from('<4sII', data)
    if magic != b'ACEC' or version != 5:
        raise ValueError(f'{path.name}: not an ACEC v5 interior placement export')
    for index in range(count):
        word, size, offset, _ = struct.unpack_from('<HIQB', data, 12 + 15 * index)
        if word not in landblocks:
            continue
        for _ in range(size):
            cell = struct.unpack_from('<HI7fHHB', data, offset)
            offset += 39
            for _ in range(cell[-3]):
                _, model, x, y, z, *_ = struct.unpack_from('<II8f', data, offset)
                offset += 40
                yield word, model, (x, y, z)
            offset += cell[-2] * 2
            surfaces = struct.unpack_from('<H', data, offset)[0]
            offset += 2 + surfaces * 4


@dataclass(frozen=True)
class Native:
    identity: int
    absolute: tuple[float, float, float]
    seed: int

    def key(self) -> str:
        return f'{self.identity}:' + ','.join(str(round_half_even(value)) for value in self.absolute)


@dataclass
class Rendered:
    """One rendered copy: its seed, or None when the component has no seed slot."""
    identity: int
    absolute: tuple[float, float, float]
    seed: int | None
    describe: str = ''


@dataclass
class Result:
    placements: dict[str, int] = field(default_factory=dict)
    presented: int = 0
    cell_statics: list[str] = field(default_factory=list)
    server_only: list[str] = field(default_factory=list)
    errors: list[str] = field(default_factory=list)


def load_natives(asset_root: Path, identities: set[int], landblocks: set[int]):
    """(outdoor native placements, EnvCell statics) of the given identities in the given
    landblocks, from the streamer's own exports."""
    outdoor = [Native(model, native_centimetres(word, local), 0)
               for name in ('landblock_objects.bin', 'landblock_scenery.bin')
               for word, model, local in _acpl_records(asset_root / name, landblocks) if model in identities]
    outdoor = [Native(item.identity, item.absolute, placement_seed(item.identity, item.absolute)) for item in outdoor]
    cells = [Native(model, native_centimetres(word, local), 0)
             for word, model, local in _envcell_statics(asset_root / 'landblock_envcells.bin', landblocks)
             if model in identities]
    return outdoor, cells


def _beneath(copy: Rendered, natives: list[Native], max_lift_cm: float) -> list[Native]:
    return [native for native in natives if native.identity == copy.identity
            and abs(copy.absolute[0] - native.absolute[0]) <= HORIZONTAL_TOLERANCE_CM
            and abs(copy.absolute[1] - native.absolute[1]) <= HORIZONTAL_TOLERANCE_CM
            and -BELOW_TOLERANCE_CM <= copy.absolute[2] - native.absolute[2] <= max_lift_cm]


def check(rendered: list[Rendered], outdoor: list[Native], cells: list[Native], max_lift_cm: float) -> Result:
    """Every seeded copy must carry the seed of the native placement beneath it. A copy
    with no exported placement is a server-only object, seeded from the server's origin
    (AcObjectMirrorObjectTick), which neither the exports nor its road-lifted, float-summed
    transform reproduce: it is listed as unverified, never passed on a guess. A copy
    without a seed slot is an EnvCell static when one stands there, else a missing binding."""
    result = Result()
    for copy in rendered:
        natives = _beneath(copy, outdoor, max_lift_cm)
        if copy.seed is None:
            if natives:
                result.errors.append(f'Missing seed binding {copy.identity:08X} at native placement '
                                     f'{natives[0].key()}: {copy.describe}')
            elif _beneath(copy, cells, BELOW_TOLERANCE_CM):
                result.cell_statics.append(f'{copy.identity:08X} {copy.describe}')
            else:
                result.errors.append(f'No seed and no known placement {copy.identity:08X} '
                                     f'{tuple(round_half_even(value) for value in copy.absolute)}: {copy.describe}')
            continue
        if natives:
            match = next((native for native in natives if native.seed == copy.seed), None)
            if match is None:
                result.errors.append(f'Placement seed mismatch {copy.identity:08X} at native {natives[0].key()}: '
                                     f'{copy.seed} != {natives[0].seed} ({copy.describe})')
                continue
            key = match.key()
            if any(abs(round_half_even(a) - round_half_even(b)) for a, b in zip(copy.absolute, match.absolute)):
                result.presented += 1
        else:
            result.server_only.append(f'{copy.identity:08X} '
                                      f'{tuple(round_half_even(value) for value in copy.absolute)} seed {copy.seed} '
                                      f'({copy.describe})')
            continue
        result.placements.setdefault(key, copy.seed)
    return result

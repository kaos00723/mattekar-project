"""Temperate coverage noise, banks and water masks (see production_v1)."""
from __future__ import annotations

import functools
import sys
from pathlib import Path as _Path
if str(_Path(__file__).resolve().parents[2]) not in sys.path:
    sys.path.insert(0, str(_Path(__file__).resolve().parents[2]))

from tools.biome.production_common_v1 import *  # noqa: F401,F403
from tools.biome.production_common_v1 import _canonical, _cell_vertices, _fail, _load_object, _load_signed_object, _pretty, _read_limited, _sha, _terrain_type  # noqa: F401
from tools.biome.production_geometry_v1 import *  # noqa: F401,F403
from tools.biome.production_geometry_v1 import _bilinear_position_height, _cell_height, _circle_intersects_cell, _desert_surface_footprint_maximum_gap_numerator, _desert_surface_footprint_supported, _desert_surface_orientation, _mul_q16_round, _point_within_capsule, _position_height, _surface_orientation, _surface_support_sample_offsets, _terrain_gradient, _terrain_split, _wrapped_position_height  # noqa: F401


def _temperate_coverage_hash01(global_x: int, global_y: int, salt: int) -> float:
    # Pure in its arguments. The corner patch noises sample the same coarse-cell corners
    # for every candidate in a cell, so the cache turns four hashes per point into lookups.
    value = salt & 0xFFFFFFFF
    value ^= (global_x * 0x9E3779B9) & 0xFFFFFFFF
    value ^= (global_y * 0x85EBCA6B) & 0xFFFFFFFF
    value ^= value >> 16
    value = (value * 0x7FEB352D) & 0xFFFFFFFF
    value ^= value >> 15
    value = (value * 0x846CA68B) & 0xFFFFFFFF
    value ^= value >> 16
    return (value & 0x00FFFFFF) / 16777216.0


def _fract(value: float) -> float:
    return value - math.floor(value)


def _temperate_value_hash(x: float, y: float) -> float:
    x = 50.0 * _fract(x * 0.3183099 + 0.71)
    y = 50.0 * _fract(y * 0.3183099 + 0.113)
    return -1.0 + 2.0 * _fract(x * y * (x + y))


# The four lattice-corner hashes of each noise cell, keyed by the cell's integer floor. The bakes
# sample thousands of points per cell, so the corners were most of the noise's cost; the hash is
# pure, and the cached values are the very floats the same calls returned. A block's four octaves
# touch a few hundred cells, so 2^16 (about 16 MiB) holds far more than a worker's neighbourhood
# while keeping a tier worker that lives for the whole world bake small.
_NOISE_CORNERS: dict[tuple[int, int], tuple[float, float, float, float]] = {}
_NOISE_CORNER_LIMIT = 1 << 16


def _temperate_noise_corners(floor_x: int, floor_y: int) -> tuple[float, float, float, float]:
    corners = _NOISE_CORNERS.get((floor_x, floor_y))
    if corners is None:
        if len(_NOISE_CORNERS) >= _NOISE_CORNER_LIMIT:
            _NOISE_CORNERS.clear()
        corners = _NOISE_CORNERS[(floor_x, floor_y)] = (
            _temperate_value_hash(floor_x, floor_y),
            _temperate_value_hash(floor_x + 1.0, floor_y),
            _temperate_value_hash(floor_x, floor_y + 1.0),
            _temperate_value_hash(floor_x + 1.0, floor_y + 1.0),
        )
    return corners


def _temperate_noise2d(x: float, y: float) -> float:
    floor_x = math.floor(x)
    floor_y = math.floor(y)
    fraction_x = x - floor_x
    fraction_y = y - floor_y
    smooth_x = fraction_x * fraction_x * (3.0 - 2.0 * fraction_x)
    smooth_y = fraction_y * fraction_y * (3.0 - 2.0 * fraction_y)
    corner_00, corner_10, corner_01, corner_11 = _temperate_noise_corners(floor_x, floor_y)
    lower = corner_00 * (1.0 - smooth_x) + corner_10 * smooth_x
    upper = corner_01 * (1.0 - smooth_x) + corner_11 * smooth_x
    return lower * (1.0 - smooth_y) + upper * smooth_y


def _temperate_apply_contrast(value: float, contrast: float) -> float:
    if contrast == 1.0:
        return value
    if contrast <= 0.0:
        return 0.5
    value = min(max(value, 0.0), 1.0)
    if value == 1.0:
        return 1.0
    return 1.0 / (1.0 + (value / (1.0 - value)) ** -contrast)


def _temperate_coverage_noise(absolute_x_cm: int, absolute_y_cm: int) -> float:
    # UE's accepted preview evaluates PCG Perlin2D after a 0.0001 scale. The
    # bake deliberately uses absolute AC coordinates and no component-seed
    # offset, so origin rebases and per-landblock generation order cannot move it.
    x = absolute_x_cm * 0.0001
    y = -absolute_y_cm * 0.0001
    value = 0.0
    strength = 1.0
    for _ in range(TEMPERATE_COVERAGE_NOISE_ITERATIONS):
        strength *= 0.5
        value += strength * _temperate_noise2d(x, y)
        x, y = x * 1.6 + y * -1.2, x * 1.2 + y * 1.6
    value = 0.5 + 0.5 * value
    return _temperate_apply_contrast(
        TEMPERATE_COVERAGE_NOISE_BRIGHTNESS + value,
        TEMPERATE_COVERAGE_NOISE_CONTRAST,
    )


# Only samples past a block's edge are cached (a block's own texels index its decoded
# planes); the limit holds far more than a region's block rims (~10 MB of tuples at the
# very worst) and then starts over.
TERRAIN_SAMPLE_CACHE_LIMIT = 1 << 16


WATER_BANK_PLANE_CACHE_LIMIT = 64


def _temperate_control_sample(
    control: TerrainControl, word: int, x: int, y: int,
) -> tuple[int, int, int, int]:
    side = control.resolution
    if 0 <= x < side and 0 <= y < side:
        # The block's own texel: its decoded planes are already cached, so index them.
        index_plane, weight_plane = control.decode(word)
        offset = (y * side + x) * 2
        return (index_plane[offset], index_plane[offset + 1],
                weight_plane[offset], weight_plane[offset + 1])
    # A texel past the block edge wraps into a neighbour (or leaves the world); the bank and
    # road neighbourhoods ask those many times, so they are cached.
    cache = getattr(control, "_samples", None)
    if cache is not None:
        hit = cache.get((word, x, y))
        if hit is not None:
            return hit
    sample = _temperate_control_sample_uncached(control, word, x, y)
    if cache is not None:
        from tools.biome import production_v1 as _facade
        if len(cache) >= _facade.TERRAIN_SAMPLE_CACHE_LIMIT:
            cache.clear()
        cache[(word, x, y)] = sample
    return sample


def _temperate_control_sample_uncached(
    control: TerrainControl, word: int, x: int, y: int,
) -> tuple[int, int, int, int]:
    side = control.resolution
    block_x = (word >> 8) & 0xFF
    block_y = word & 0xFF
    while x < 0:
        block_x -= 1
        x += side
    while x >= side:
        block_x += 1
        x -= side
    while y < 0:
        block_y -= 1
        y += side
    while y >= side:
        block_y += 1
        y -= side
    if not 0 <= block_x <= 0xFE or not 0 <= block_y <= 0xFE:
        # The bank/road neighborhood may straddle the finite exterior world. Outside
        # samples carry neither a road signal nor a masked terrain type.
        return 0xFF, 0xFF, 0, 0
    sample_word = (block_x << 8) | block_y
    index_plane, weight_plane = control.decode(sample_word)
    offset = (y * side + x) * 2
    return (
        index_plane[offset], index_plane[offset + 1],
        weight_plane[offset], weight_plane[offset + 1],
    )


def _temperate_terrain_type_coverage(
    sample: tuple[int, int, int, int], terrain_type: int,
) -> float:
    primary, secondary, blend_byte, _road = sample
    blend = blend_byte / 255.0
    return (
        (1.0 - blend if primary == terrain_type else 0.0)
        + (blend if secondary == terrain_type else 0.0)
    )


@functools.lru_cache(maxsize=None)
def _temperate_bank_disc(bank_texels: int) -> tuple[tuple[int, int], ...]:
    return tuple(
        (delta_x, delta_y)
        for delta_y in range(-bank_texels, bank_texels + 1)
        for delta_x in range(-bank_texels, bank_texels + 1)
        if delta_x * delta_x + delta_y * delta_y <= bank_texels * bank_texels
    )


@functools.lru_cache(maxsize=None)
def _temperate_bank_disc_rows(bank_texels: int) -> tuple[tuple[int, int], ...]:
    """The same disc as (delta_y, half_width) rows: a row holds exactly the delta_x with
    delta_x * delta_x <= bank_texels ** 2 - delta_y ** 2, i.e. |delta_x| <= isqrt(that)."""
    return tuple(
        (delta_y, math.isqrt(bank_texels * bank_texels - delta_y * delta_y))
        for delta_y in range(-bank_texels, bank_texels + 1)
    )


def _temperate_water_within_bank(
    control: TerrainControl, word: int, x: int, y: int, bank_texels: int,
) -> bool:
    """True when any texel within bank_texels of (x, y) reaches the water threshold.

    The predicate per texel is fixed once the planes are decoded, and every texel of a
    block asks it for the same disc of neighbours, so the block's answers are computed
    once: the water texels of the block and a bank_texels ring of its neighbours (read
    exactly as the per-call sampling reads them), dilated by the disc into one bit row per
    block row. A point outside the block, or a control missing an in-world neighbour,
    keeps the per-point scan, so a query that never touched the missing block still
    succeeds and one that did still fails the same way."""
    side = control.resolution
    planes = getattr(control, "_water_bank_planes", None)
    key = (word, bank_texels)
    rows = planes.get(key, False) if planes is not None else None
    if rows is False:
        rows = _water_bank_rows(control, word, bank_texels)
        from tools.biome import production_v1 as _facade
        if len(planes) >= _facade.WATER_BANK_PLANE_CACHE_LIMIT:
            planes.clear()
        planes[key] = rows
    if rows is None or not (0 <= x < side and 0 <= y < side):
        return any(
            _temperate_terrain_type_coverage(
                _temperate_control_sample(control, word, x + delta_x, y + delta_y),
                TEMPERATE_COVERAGE_WATER_TERRAIN_TYPE,
            ) >= TEMPERATE_COVERAGE_WATER_THRESHOLD
            for delta_x, delta_y in _temperate_bank_disc(bank_texels)
        )
    return bool((rows[y] >> (x + bank_texels)) & 1)


def _water_bank_rows(control: TerrainControl, word: int, bank_texels: int) -> tuple[int, ...] | None:
    """One int per block row whose bit (x + bank_texels) answers _temperate_water_within_bank
    at (x, y); None when an in-world neighbour is absent."""
    channels = _padded_channel_rows(control, word, bank_texels)
    if channels is None:
        return None
    water = TEMPERATE_COVERAGE_WATER_TERRAIN_TYPE
    bits = []
    for primary, secondary, blend, _road in zip(*channels):
        if water not in primary and water not in secondary:
            bits.append(0)
            continue
        row = bytearray(len(primary))
        for index, (first, second, weight) in enumerate(zip(primary, secondary, blend)):
            if _temperate_terrain_type_coverage(
                    (first, second, weight, 0), water) >= TEMPERATE_COVERAGE_WATER_THRESHOLD:
                row[index] = 1
        bits.append(_row_bits(bytes(row)))
    return _dilated_rows(bits, _temperate_bank_disc_rows(bank_texels), bank_texels, control.resolution)


def _padded_channel_rows(
    control: TerrainControl, word: int, pad: int,
) -> tuple[tuple[bytes, ...], ...] | None:
    """The block's control bytes and a `pad`-texel ring of its neighbours as four channels
    (primary, secondary, blend, road), each a tuple of padded rows: the very bytes
    _temperate_control_sample answers at (x, y) for -pad <= x, y < side + pad, outside the
    world (0xFF, 0xFF, 0, 0). None when an in-world neighbour is absent, so a caller keeps its
    per-point path and that path's failure for a query that reaches the missing block."""
    if not _bank_neighbours_present(control, word):
        return None
    side = control.resolution
    if pad > side:
        return None
    block_x = (word >> 8) & 0xFF
    block_y = word & 0xFF
    outside = tuple(bytes((value,)) * (side * side) for value in (0xFF, 0xFF, 0, 0))
    planes: dict[tuple[int, int], tuple[bytes, ...]] = {}
    for delta_y in (-1, 0, 1):
        for delta_x in (-1, 0, 1):
            neighbour_x = block_x + delta_x
            neighbour_y = block_y + delta_y
            if not (0 <= neighbour_x <= 0xFE and 0 <= neighbour_y <= 0xFE):
                planes[(delta_x, delta_y)] = outside
                continue
            index_plane, weight_plane = control.decode((neighbour_x << 8) | neighbour_y)
            planes[(delta_x, delta_y)] = (
                index_plane[0::2], index_plane[1::2], weight_plane[0::2], weight_plane[1::2])
    channels = []
    for channel in range(4):
        rows = []
        for padded_y in range(-pad, side + pad):
            delta_y = -1 if padded_y < 0 else (1 if padded_y >= side else 0)
            row_start = (padded_y - delta_y * side) * side
            left = planes[(-1, delta_y)][channel]
            centre = planes[(0, delta_y)][channel]
            right = planes[(1, delta_y)][channel]
            rows.append(
                left[row_start + side - pad:row_start + side]
                + centre[row_start:row_start + side]
                + right[row_start:row_start + pad])
        channels.append(tuple(rows))
    return tuple(channels)


_BIT_DIGITS = bytes.maketrans(b"\x00\x01", b"01")


def _row_bits(row: bytes) -> int:
    """A 0/1 byte row as an int whose bit i is row[i]."""
    return int(row[::-1].translate(_BIT_DIGITS), 2) if row else 0


def _dilated_rows(rows: list[int], disc_rows, pad: int, side: int) -> tuple[int, ...]:
    """For each in-block row y, an int whose bit (x + pad) is set when any set bit of the
    padded `rows` lies in the disc (delta_y, half_width) around (x + pad, y + pad)."""
    horizontal: dict[int, list[int]] = {}
    for _delta_y, half_width in disc_rows:
        if half_width in horizontal:
            continue
        spread = []
        for row in rows:
            value = row
            for shift in range(1, half_width + 1):
                value |= (row << shift) | (row >> shift)
            spread.append(value)
        horizontal[half_width] = spread
    result = []
    for y in range(side):
        value = 0
        for delta_y, half_width in disc_rows:
            value |= horizontal[half_width][y + pad + delta_y]
        result.append(value)
    return tuple(result)


def _bank_neighbours_present(control: TerrainControl, word: int) -> bool:
    block_x = (word >> 8) & 0xFF
    block_y = word & 0xFF
    for delta_y in (-1, 0, 1):
        for delta_x in (-1, 0, 1):
            neighbour_x = block_x + delta_x
            neighbour_y = block_y + delta_y
            if not (0 <= neighbour_x <= 0xFE and 0 <= neighbour_y <= 0xFE):
                continue  # outside the world: sampled as empty, never decoded
            if ((neighbour_x << 8) | neighbour_y) not in control.entries:
                return False
    return True


def _temperate_coverage_masked(
    control: TerrainControl, word: int, x: int, y: int,
) -> bool:
    if _coverage_road_masked(control, word, x, y):
        return True
    if _coverage_water_bank_masked(control, word, x, y):
        return True
    obsidian = _temperate_terrain_type_coverage(
        _temperate_control_sample(control, word, x, y),
        TEMPERATE_COVERAGE_OBSIDIAN_TERRAIN_TYPE,
    )
    if obsidian >= 0.25:
        t = min(max((obsidian - 0.25) / 0.5, 0.0), 1.0)
        exclusion_chance = t * t * (3.0 - 2.0 * t)
        global_x = ((word >> 8) & 0xFF) * control.resolution + x
        global_y = (word & 0xFF) * control.resolution + y
        if _temperate_coverage_hash01(
            global_x, global_y, 0x4F425349,
        ) < exclusion_chance:
            return True
    return False


def _coverage_water_bank_masked(
    control: TerrainControl, word: int, x: int, y: int,
) -> bool:
    """The 6 m water-bank band, shared by compact coverage and family dressing."""
    return _temperate_water_within_bank(control, word, x, y, _bank_texels(control.resolution))


@functools.lru_cache(maxsize=None)
def _bank_texels(resolution: int) -> int:
    return math.ceil(TEMPERATE_COVERAGE_BANK_WIDTH_CM / (GRID_SIDE * CELL_CENTIMETERS / resolution))


def _coverage_road_masked(
    control: TerrainControl, word: int, x: int, y: int,
) -> bool:
    """Feathered road thinning, shared by compact coverage and family dressing."""
    side = control.resolution
    if 0 <= x < side and 0 <= y < side:
        near = _road_near_rows(control, word)
        if near is not None and not (near[y] >> (x + 1)) & 1:
            # No texel of the 3x3 neighbourhood reaches the threshold: nearby_road below.
            return False
    direct = _temperate_control_sample(control, word, x, y)
    direct_road = direct[3] / 255.0
    nearby_road = max(
        _temperate_control_sample(control, word, x + dx, y + dy)[3] / 255.0
        for dy in range(-1, 2) for dx in range(-1, 2)
    )
    if nearby_road >= TEMPERATE_COVERAGE_ROAD_THRESHOLD:
        strength = min(max(
            ((direct_road if direct_road >= TEMPERATE_COVERAGE_ROAD_THRESHOLD
              else nearby_road) - TEMPERATE_COVERAGE_ROAD_THRESHOLD)
            / max(0.001, 1.0 - TEMPERATE_COVERAGE_ROAD_THRESHOLD),
            0.0,
        ), 1.0)
        exclusion_chance = (
            0.72 + (0.90 - 0.72) * strength
            if direct_road >= TEMPERATE_COVERAGE_ROAD_THRESHOLD
            else 0.28 + (0.48 - 0.28) * strength
        )
        global_x = ((word >> 8) & 0xFF) * control.resolution + x
        global_y = (word & 0xFF) * control.resolution + y
        coarse = _temperate_coverage_hash01(
            global_x // 3, global_y // 3, 0x524F4144,
        )
        fine = _temperate_coverage_hash01(global_x, global_y, 0x45444745)
        if coarse * 0.65 + fine * 0.35 < exclusion_chance:
            return True
    return False


_ROAD_HOT_DIGITS = bytes(
    ord("1") if value / 255.0 >= TEMPERATE_COVERAGE_ROAD_THRESHOLD else ord("0") for value in range(256))


def _road_near_rows(control: TerrainControl, word: int) -> tuple[int, ...] | None:
    """One int per block row whose bit (x + 1) is set when a texel of the 3x3 neighbourhood
    of (x, y) reaches the road threshold, cached per block like the water-bank rows; None
    when the control keeps no cache or an in-world neighbour is absent (the per-point path
    then answers)."""
    cache = getattr(control, "_road_near_rows", None)
    if cache is None:
        return None
    rows = cache.get(word, False)
    if rows is False:
        rows = None
        channels = _padded_channel_rows(control, word, 1)
        if channels is not None:
            hot = [int(row[::-1].translate(_ROAD_HOT_DIGITS), 2) for row in channels[3]]
            rows = _dilated_rows(hot, ((-1, 1), (0, 1), (1, 1)), 1, control.resolution)
        from tools.biome import production_v1 as _facade
        if len(cache) >= _facade.WATER_BANK_PLANE_CACHE_LIMIT:
            cache.clear()
        cache[word] = rows
    return rows

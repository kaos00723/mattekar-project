"""Read and write 8-bit RGB/RGBA PNGs with the standard library alone (no Pillow in the harness)."""
import struct
import zlib

SIGNATURE = b'\x89PNG\r\n\x1a\n'


def _paeth(left, above, upper_left):
    estimate = left + above - upper_left
    to_left = abs(estimate - left)
    to_above = abs(estimate - above)
    to_upper_left = abs(estimate - upper_left)
    if to_left <= to_above and to_left <= to_upper_left:
        return left
    return above if to_above <= to_upper_left else upper_left


def decode(payload: bytes):
    """(width, height, RGBA bytes) of a non-interlaced 8-bit RGB or RGBA PNG; ValueError for anything else."""
    if payload[:8] != SIGNATURE:
        raise ValueError('not a PNG')
    cursor = 8
    width = height = channels = 0
    compressed = bytearray()
    while cursor + 8 <= len(payload):
        count, kind = struct.unpack_from('>I4s', payload, cursor)
        data = payload[cursor + 8:cursor + 8 + count]
        cursor += 12 + count
        if kind == b'IHDR':
            width, height, depth, color_type, _, _, interlace = struct.unpack('>IIBBBBB', data)
            if depth != 8 or color_type not in (2, 6) or interlace:
                raise ValueError('unsupported PNG layout (8-bit RGB or RGBA, not interlaced)')
            channels = 3 if color_type == 2 else 4
        elif kind == b'IDAT':
            compressed.extend(data)
        elif kind == b'IEND':
            break
    if not channels:
        raise ValueError('PNG has no header')
    filtered = zlib.decompress(bytes(compressed))
    stride = width * channels
    rows = bytearray(height * stride)
    source = 0
    for row in range(height):
        kind = filtered[source]
        source += 1
        target = row * stride
        for column in range(stride):
            raw = filtered[source]
            source += 1
            left = rows[target + column - channels] if column >= channels else 0
            above = rows[target + column - stride] if row else 0
            upper_left = rows[target + column - stride - channels] if row and column >= channels else 0
            if kind == 0:
                predictor = 0
            elif kind == 1:
                predictor = left
            elif kind == 2:
                predictor = above
            elif kind == 3:
                predictor = (left + above) // 2
            elif kind == 4:
                predictor = _paeth(left, above, upper_left)
            else:
                raise ValueError('unsupported PNG row filter')
            rows[target + column] = (raw + predictor) & 0xFF
    if channels == 4:
        return width, height, bytes(rows)
    rgba = bytearray(width * height * 4)
    for pixel in range(width * height):
        rgba[pixel * 4:pixel * 4 + 3] = rows[pixel * 3:pixel * 3 + 3]
        rgba[pixel * 4 + 3] = 255
    return width, height, bytes(rgba)


def _chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xFFFFFFFF)


def encode(width, height, rgba: bytes):
    """An 8-bit RGBA PNG of these pixels (rows unfiltered, compressed at the highest level)."""
    stride = width * 4
    raw = b''.join(b'\x00' + rgba[row * stride:(row + 1) * stride] for row in range(height))
    header = struct.pack('>IIBBBBB', width, height, 8, 6, 0, 0, 0)
    return SIGNATURE + _chunk(b'IHDR', header) + _chunk(b'IDAT', zlib.compress(raw, 9)) + _chunk(b'IEND', b'')

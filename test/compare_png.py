#!/usr/bin/env python3
"""Compare decoded PNG pixels without relying on Netpbm representation."""

import argparse
import struct
import sys
import zlib
from dataclasses import dataclass
from pathlib import Path


MAX_SAMPLE = 65535
PNG_SIGNATURE = b'\x89PNG\r\n\x1a\n'
CHANNELS = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}


class PngError(ValueError):
    pass


@dataclass
class PngImage:
    width: int
    height: int
    pixels: list[tuple[int, int, int, int]]


def unpack_samples(row, count, depth):
    if depth == 8:
        return list(row[:count])
    if depth == 16:
        return [int.from_bytes(row[i:i + 2], 'big')
                for i in range(0, 2 * count, 2)]
    mask = (1 << depth) - 1
    return [(row[(i * depth) // 8] >> (8 - depth - (i * depth) % 8)) & mask
            for i in range(count)]


def unfilter_row(kind, data, previous, bpp):
    output = bytearray(data)
    if kind not in range(5):
        raise PngError(f'unknown PNG filter {kind}')
    for index in range(len(output)):
        left = output[index - bpp] if index >= bpp else 0
        upper = previous[index]
        upper_left = previous[index - bpp] if index >= bpp else 0
        if kind == 1:
            predictor = left
        elif kind == 2:
            predictor = upper
        elif kind == 3:
            predictor = (left + upper) // 2
        elif kind == 4:
            predicted = left + upper - upper_left
            distances = (abs(predicted - left), abs(predicted - upper),
                         abs(predicted - upper_left))
            predictor = (left, upper, upper_left)[distances.index(min(distances))]
        else:
            predictor = 0
        output[index] = (output[index] + predictor) & 255
    return output


def read_png(path):
    data = Path(path).read_bytes()
    if not data.startswith(PNG_SIGNATURE):
        raise PngError(f'{path}: invalid PNG signature')
    pos = len(PNG_SIGNATURE)
    header = None
    palette = None
    transparency = None
    compressed = bytearray()
    ended = False
    while pos + 12 <= len(data):
        length = int.from_bytes(data[pos:pos + 4], 'big')
        kind = data[pos + 4:pos + 8]
        end = pos + 12 + length
        if end > len(data):
            raise PngError(f'{path}: truncated PNG chunk')
        payload = data[pos + 8:pos + 8 + length]
        crc = int.from_bytes(data[pos + 8 + length:end], 'big')
        if zlib.crc32(kind + payload) != crc:
            raise PngError(f'{path}: invalid PNG chunk CRC')
        pos = end
        if kind == b'IHDR':
            if header is not None or length != 13:
                raise PngError(f'{path}: invalid PNG header')
            header = struct.unpack('>IIBBBBB', payload)
        elif kind == b'PLTE':
            if length == 0 or length % 3 or length > 768:
                raise PngError(f'{path}: invalid PNG palette')
            palette = [tuple(payload[i:i + 3])
                       for i in range(0, length, 3)]
        elif kind == b'tRNS':
            transparency = payload
        elif kind == b'IDAT':
            compressed.extend(payload)
        elif kind == b'IEND':
            if length != 0 or pos != len(data):
                raise PngError(f'{path}: invalid PNG end marker')
            ended = True
            break
        elif kind and kind[0] & 32 == 0:
            raise PngError(f'{path}: unknown critical PNG chunk {kind!r}')
    if not ended or header is None:
        raise PngError(f'{path}: incomplete PNG')
    width, height, depth, color, compression, filtering, interlace = header
    if not 0 < width <= 16000000 or not 0 < height <= 16000000 or width * height > 16000000:
        raise PngError(f'{path}: invalid or excessive PNG dimensions')
    if color not in CHANNELS or depth not in (1, 2, 4, 8, 16):
        raise PngError(f'{path}: unsupported PNG pixel format')
    if (color in (2, 4, 6) and depth < 8 or
            color == 3 and (depth == 16 or palette is None)):
        raise PngError(f'{path}: invalid PNG color depth or palette')
    if compression != 0 or filtering != 0 or interlace != 0:
        raise PngError(f'{path}: unsupported PNG compression/filter/interlace method')
    if transparency is not None:
        lengths = {0: 2, 2: 6, 3: len(transparency)}
        if color not in lengths or len(transparency) != lengths[color]:
            raise PngError(f'{path}: invalid PNG transparency chunk')
        if color == 3 and len(transparency) > len(palette):
            raise PngError(f'{path}: transparency exceeds palette')
    channels = CHANNELS[color]
    row_size = (width * channels * depth + 7) // 8
    bpp = max(1, (channels * depth + 7) // 8)
    expected_bytes = (row_size + 1) * height
    try:
        decompressor = zlib.decompressobj()
        raw = decompressor.decompress(compressed, expected_bytes + 1)
        if (len(raw) != expected_bytes or not decompressor.eof or
                decompressor.unconsumed_tail or decompressor.unused_data):
            raise PngError(f'{path}: invalid PNG scanline size')
    except zlib.error as exc:
        raise PngError(f'{path}: invalid compressed PNG data: {exc}') from exc
    tgray = int.from_bytes(transparency, 'big') if color == 0 and transparency else None
    trgb = struct.unpack('>HHH', transparency) if color == 2 and transparency else None
    pixels = []
    previous = bytearray(row_size)
    offset = 0
    factor = MAX_SAMPLE // ((1 << depth) - 1)
    for _ in range(height):
        kind = raw[offset]
        row = unfilter_row(kind, raw[offset + 1:offset + 1 + row_size],
                           previous, bpp)
        offset += row_size + 1
        samples = unpack_samples(row, width * channels, depth)
        previous = row
        for col in range(width):
            items = samples[col * channels:(col + 1) * channels]
            if color == 0:
                value = items[0] * factor
                alpha = 0 if items[0] == tgray else MAX_SAMPLE
                pixels.append((value, value, value, alpha))
            elif color == 2:
                alpha = 0 if tuple(items) == trgb else MAX_SAMPLE
                pixels.append((*[item * factor for item in items], alpha))
            elif color == 3:
                index = items[0]
                if index >= len(palette):
                    raise PngError(f'{path}: palette index out of bounds')
                rgb = tuple(value * 257 for value in palette[index])
                alpha = (transparency[index] if transparency is not None and
                         index < len(transparency) else 255) * 257
                pixels.append((*rgb, alpha))
            elif color == 4:
                value, alpha = (item * factor for item in items)
                pixels.append((value, value, value, alpha))
            else:
                pixels.append(tuple(item * factor for item in items))
    return PngImage(width, height, pixels)


def parse_background(value):
    if value.startswith('#'):
        hexdigits = value[1:]
        if len(hexdigits) == 3:
            hexdigits = ''.join(digit * 2 for digit in hexdigits)
        if len(hexdigits) != 6:
            raise PngError(f'invalid background color {value!r}')
        try:
            return tuple(int(hexdigits[i:i + 2], 16) * 257
                         for i in (0, 2, 4))
        except ValueError as exc:
            raise PngError(f'invalid background color {value!r}') from exc
    try:
        components = [float(component) for component in value.split(',')]
    except ValueError as exc:
        raise PngError(f'invalid background color {value!r}') from exc
    if len(components) != 3 or not all(0 <= v <= 1 for v in components):
        raise PngError(f'invalid background color {value!r}')
    return tuple(round(v * MAX_SAMPLE) for v in components)


def composite(pixel, background, preserve_alpha=False):
    if background is None:
        return pixel
    alpha = pixel[3]
    return (*[(pixel[i] * alpha + background[i] * (MAX_SAMPLE - alpha)
               + MAX_SAMPLE // 2) // MAX_SAMPLE for i in range(3)],
            pixel[3] if preserve_alpha else MAX_SAMPLE)


def compare(expected, actual, expected_background=None, actual_background=None,
            ignore_alpha=False):
    if (expected.width, expected.height) != (actual.width, actual.height):
        raise PngError('PNG dimensions differ: '
                       f'{expected.width}x{expected.height} != '
                       f'{actual.width}x{actual.height}')
    for index, (left, right) in enumerate(zip(expected.pixels, actual.pixels)):
        left = composite(left, expected_background)
        right = composite(right, actual_background, preserve_alpha=True)
        x, y = index % expected.width, index // expected.width
        if not ignore_alpha and left[3] != right[3]:
            raise PngError(f'alpha differs at ({x},{y}): '
                           f'{left[3]}/{MAX_SAMPLE} != {right[3]}/{MAX_SAMPLE}')
        if left[3] == right[3] == 0:
            continue
        if left[:3] != right[:3]:
            raise PngError(f'color differs at ({x},{y}): '
                           f'{left[:3]} != {right[:3]}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('expected')
    parser.add_argument('actual')
    parser.add_argument('--expected-background')
    parser.add_argument('--actual-background')
    parser.add_argument('--ignore-alpha', action='store_true')
    args = parser.parse_args()
    try:
        expected = read_png(args.expected)
        actual = read_png(args.actual)
        expected_background = (parse_background(args.expected_background)
                               if args.expected_background else None)
        actual_background = (parse_background(args.actual_background)
                             if args.actual_background else None)
        compare(expected, actual, expected_background, actual_background,
                args.ignore_alpha)
    except (OSError, PngError) as exc:
        print(f'PNG comparison failed: {exc}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
"""Compare PNM image pixels, independently of Netpbm's output encoding."""

import argparse
import sys
from dataclasses import dataclass
from pathlib import Path


class PnmError(ValueError):
    pass


@dataclass
class PnmImage:
    width: int
    height: int
    channels: int
    maxval: int
    samples: list[int]

    def pixel(self, index):
        start = index * self.channels
        if self.channels == 1:
            value = self.samples[start]
            return (value, value, value)
        return tuple(self.samples[start:start + 3])


def read_pnm(path):
    data = Path(path).read_bytes()
    pos = 0
    whitespace = b' \t\r\n\v\f'

    def token():
        nonlocal pos
        while pos < len(data):
            if data[pos] in whitespace:
                pos += 1
            elif data[pos] == 35:
                end = data.find(b'\n', pos)
                pos = len(data) if end < 0 else end + 1
            else:
                break
        start = pos
        while pos < len(data) and data[pos] not in whitespace + b'#':
            pos += 1
        return data[start:pos] if start != pos else None

    def number(label):
        value = token()
        if value is None or not value.isdigit():
            raise PnmError(f'{path}: invalid {label}')
        return int(value)

    signature = token()
    if signature not in (b'P1', b'P2', b'P3', b'P4', b'P5', b'P6'):
        raise PnmError(f'{path}: unsupported PNM signature {signature!r}')
    kind = int(signature[1:])
    width = number('width')
    height = number('height')
    if width == 0 or height == 0 or width * height > 100_000_000:
        raise PnmError(f'{path}: invalid or excessive dimensions')
    maxval = 1 if kind in (1, 4) else number('maxval')
    if not 1 <= maxval <= 65535:
        raise PnmError(f'{path}: invalid maxval')
    channels = 3 if kind in (3, 6) else 1
    count = width * height * channels

    if kind <= 3:
        samples = [number('sample') for _ in range(count)]
        if token() is not None:
            raise PnmError(f'{path}: unexpected extra PNM samples')
    else:
        if pos >= len(data) or data[pos] not in whitespace:
            raise PnmError(f'{path}: missing binary PNM separator')
        separator = data[pos]
        pos += 1
        if separator == 13 and pos < len(data) and data[pos] == 10:
            pos += 1
        payload = data[pos:]
        if kind == 4:
            row_bytes = (width + 7) // 8
            if len(payload) != height * row_bytes:
                raise PnmError(f'{path}: invalid PBM data size')
            samples = []
            for row in range(height):
                for column in range(width):
                    byte = payload[row * row_bytes + column // 8]
                    samples.append(1 - ((byte >> (7 - column % 8)) & 1))
        else:
            sample_bytes = 1 if maxval < 256 else 2
            if len(payload) != count * sample_bytes:
                raise PnmError(f'{path}: invalid PNM data size')
            if sample_bytes == 1:
                samples = list(payload)
            else:
                samples = [int.from_bytes(payload[i:i + 2], 'big')
                           for i in range(0, len(payload), 2)]

    if kind == 1:
        if any(value not in (0, 1) for value in samples):
            raise PnmError(f'{path}: invalid PBM sample')
        samples = [1 - value for value in samples]
    if any(value < 0 or value > maxval for value in samples):
        raise PnmError(f'{path}: sample exceeds maxval')
    return PnmImage(width, height, channels, maxval, samples)


def same_sample(left, left_max, right, right_max):
    return left * right_max == right * left_max


def compare(expected, actual, alpha=False, mask=None):
    if (expected.width, expected.height) != (actual.width, actual.height):
        raise PnmError('dimensions differ: '
                       f'{expected.width}x{expected.height} != '
                       f'{actual.width}x{actual.height}')
    if mask is not None and (mask.width, mask.height) != (
            expected.width, expected.height):
        raise PnmError('alpha and color dimensions differ')
    for index in range(expected.width * expected.height):
        if mask is not None and mask.pixel(index)[0] == 0:
            continue
        left = expected.pixel(index)
        right = actual.pixel(index)
        if alpha and (left[0] != left[1] or left[0] != left[2] or
                      right[0] != right[1] or right[0] != right[2]):
            raise PnmError('alpha data must be grayscale')
        channels = 1 if alpha else 3
        for channel in range(channels):
            if not same_sample(left[channel], expected.maxval,
                               right[channel], actual.maxval):
                x = index % expected.width
                y = index // expected.width
                kind = 'alpha' if alpha else 'color'
                raise PnmError(f'{kind} differs at ({x},{y}): '
                               f'{left}/{expected.maxval} != '
                               f'{right}/{actual.maxval}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('expected')
    parser.add_argument('actual')
    parser.add_argument('--alpha', nargs=2, metavar=('EXPECTED', 'ACTUAL'))
    parser.add_argument('--mask', action='store_true',
                        help='ignore color at fully transparent pixels')
    args = parser.parse_args()
    if args.mask and not args.alpha:
        parser.error('--mask requires --alpha')
    try:
        expected = read_pnm(args.expected)
        actual = read_pnm(args.actual)
        mask = None
        if args.alpha:
            expected_alpha = read_pnm(args.alpha[0])
            actual_alpha = read_pnm(args.alpha[1])
            compare(expected_alpha, actual_alpha, alpha=True)
            if args.mask:
                mask = expected_alpha
        compare(expected, actual, mask=mask)
    except (OSError, PnmError) as exc:
        print(f'PNM comparison failed: {exc}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())

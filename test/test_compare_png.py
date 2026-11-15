#!/usr/bin/env python3
"""Regression tests for the Netpbm-independent PNG comparison path."""

import struct
import subprocess
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

from compare_png import PngError, compare, parse_background, read_png


PNG_SIGNATURE = b'\x89PNG\r\n\x1a\n'


def chunk(kind, payload):
    return (struct.pack('>I', len(payload)) + kind + payload +
            struct.pack('>I', zlib.crc32(kind + payload)))


def image(width, height, depth, color, rows, palette=None, transparency=None):
    contents = PNG_SIGNATURE + chunk(b'IHDR', struct.pack('>IIBBBBB',
                                    width, height, depth, color, 0, 0, 0))
    if palette is not None:
        contents += chunk(b'PLTE', palette)
    if transparency is not None:
        contents += chunk(b'tRNS', transparency)
    return contents + chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b'')


class ComparePngTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.folder = Path(self.temp.name)
        self.script = Path(__file__).with_name('compare_png.py')

    def write(self, name, contents):
        path = self.folder / name
        path.write_bytes(contents)
        return path

    def run_compare(self, expected, actual, *args):
        return subprocess.run([sys.executable, str(self.script),
                               str(expected), str(actual), *args],
                              capture_output=True, text=True, check=False)

    def test_palette_and_rgb_with_transparency_match(self):
        expected = self.write('palette.png', image(2, 1, 1, 3,
                              b'\x00\x40', palette=b'\x00\x00\x00\xff\x00\x00',
                              transparency=b'\x00\xff'))
        actual = self.write('rgb.png', image(2, 1, 8, 2,
                            b'\x00\x00\x00\x00\xff\x00\x00',
                            transparency=b'\x00\x00\x00\x00\x00\x00'))
        self.assertEqual(self.run_compare(expected, actual).returncode, 0)

    def test_color_difference_under_zero_alpha_is_ignored(self):
        a = self.write('a.png', image(1, 1, 8, 6,
                       b'\x00\x10\x20\x30\x00'))
        b = self.write('b.png', image(1, 1, 8, 6,
                       b'\x00\xff\xff\xff\x00'))
        self.assertEqual(self.run_compare(a, b).returncode, 0)

    def test_alpha_difference_is_rejected(self):
        a = self.write('a.png', image(1, 1, 8, 6,
                       b'\x00\x10\x20\x30\x00'))
        b = self.write('b.png', image(1, 1, 8, 6,
                       b'\x00\x10\x20\x30\xff'))
        result = self.run_compare(a, b)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('alpha differs', result.stderr)

    def test_visible_color_difference_is_rejected(self):
        a = self.write('a.png', image(1, 1, 8, 6,
                       b'\x00\x10\x20\x30\xff'))
        b = self.write('b.png', image(1, 1, 8, 6,
                       b'\x00\x10\x21\x30\xff'))
        result = self.run_compare(a, b)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('color differs', result.stderr)

    def test_compositing_reference_onto_background(self):
        transparent = self.write('transparent.png', image(1, 1, 8, 6,
                                 b'\x00\x00\x00\x00\x00'))
        solid = self.write('solid.png', image(1, 1, 8, 2,
                           b'\x00\xf4\xf4\xf4'))
        self.assertNotEqual(self.run_compare(transparent, solid).returncode, 0)
        self.assertEqual(self.run_compare(transparent, solid,
                         '--expected-background', '#F4F4F4').returncode, 0)

    def test_compositing_actual_preserves_alpha_comparison(self):
        expected = self.write('expected.png', image(1, 1, 8, 6,
                              b'\x00\x00\x00\x00\x00'))
        transparent = self.write('transparent.png', image(1, 1, 8, 2,
                                 b'\x00\x01\x01\x01',
                                 transparency=b'\x00\x01\x00\x01\x00\x01'))
        opaque = self.write('opaque.png', image(1, 1, 8, 2,
                            b'\x00\x01\x01\x01'))
        self.assertEqual(self.run_compare(expected, transparent,
                         '--actual-background', '0,0,0').returncode, 0)
        result = self.run_compare(expected, opaque,
                                  '--actual-background', '0,0,0')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('alpha differs', result.stderr)

    def test_png_filters_and_gray_depth(self):
        plain = self.write('plain.png', image(2, 1, 1, 0, b'\x00\x40'))
        sub = self.write('sub.png', image(2, 1, 8, 0, b'\x01\x00\xff'))
        self.assertEqual(self.run_compare(plain, sub).returncode, 0)
        filtered = self.write('filtered.png', image(2, 2, 8, 0,
                              b'\x00\x00\xff\x02\x00\x00'))
        unfiltered = self.write('unfiltered.png', image(2, 2, 8, 0,
                                b'\x00\x00\xff\x00\x00\xff'))
        self.assertEqual(self.run_compare(filtered, unfiltered).returncode, 0)

    def test_sixteen_bit_grayscale(self):
        hi = self.write('high.png', image(1, 1, 16, 0, b'\x00\xff\xff'))
        lo = self.write('low.png', image(1, 1, 8, 0, b'\x00\xff'))
        self.assertEqual(self.run_compare(hi, lo).returncode, 0)

    def test_different_dimensions_fail(self):
        a = self.write('a.png', image(1, 1, 8, 0, b'\x00\x00'))
        b = self.write('b.png', image(2, 1, 8, 0, b'\x00\x00\x00'))
        self.assertNotEqual(self.run_compare(a, b).returncode, 0)

    def test_corrupted_png_is_rejected(self):
        good = image(1, 1, 8, 0, b'\x00\x00')
        corrupted = bytearray(good)
        corrupted[35] ^= 1
        a = self.write('a.png', good)
        b = self.write('b.png', corrupted)
        self.assertNotEqual(self.run_compare(a, b).returncode, 0)
        with self.assertRaises(PngError):
            read_png(b)

    def test_three_previous_legacy_failures(self):
        root = Path(__file__).resolve().parent.parent
        executable = root / 'bin/xcf2png'
        if not executable.is_file():
            self.skipTest('xcf2png must be built for the integration tests')
        cases = (
            ('crisp1', 'modetest', ('-S16x20', '-O48,46', '-c', '-f'),
             None, '0,0,0'),
            ('i255t', 'i255', ('-O0,2', '-b', '#F4F4F4'),
             '#F4F4F4', None),
            ('i255tt', 'i255', ('-O2,0', '-b', '#6c3'),
             '#66CC33', None),
        )
        for name, source, flags, expected_background, actual_background in cases:
            with self.subTest(name=name):
                actual = self.folder / f'{name}.png'
                subprocess.run([str(executable), '-o', str(actual),
                                str(root / 'test/source' / f'{source}.xcf.gz'),
                                *flags], check=True, capture_output=True)
                expected = root / 'test/answer' / f'{name}.png'
                compare(read_png(expected), read_png(actual),
                        parse_background(expected_background)
                        if expected_background else None,
                        parse_background(actual_background)
                        if actual_background else None)

    def test_real_legacy_fixture(self):
        fixture = Path(__file__).with_name('answer') / 'crisp1.png'
        if fixture.is_file():
            a = read_png(fixture)
            self.assertEqual((a.width, a.height), (16, 20))
            self.assertEqual(a.pixels[13][3], 0)


if __name__ == '__main__':
    unittest.main()

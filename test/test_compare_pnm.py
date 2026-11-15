#!/usr/bin/env python3
"""Regression tests for representation-independent legacy PNM comparisons."""

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from compare_pnm import PnmError, compare, read_pnm


class ComparePnmTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.folder = Path(self.temp.name)
        self.script = Path(__file__).with_name('compare_pnm.py')

    def write(self, name, content):
        path = self.folder / name
        path.write_bytes(content)
        return path

    def run_compare(self, expected, actual, *args):
        return subprocess.run([sys.executable, str(self.script),
                               str(expected), str(actual), *map(str, args)],
                              text=True, capture_output=True, check=False)

    def test_pbm_pgm_ppm_match(self):
        pbm = self.write('black white.pbm', b'P4\n2 1\n\x80')
        pgm = self.write('gray.pgm', b'P5\n2 1\n255\n\x00\xff')
        ppm = self.write('rgb.ppm', b'P6\n2 1\n255\n'
                         + bytes((0, 0, 0, 255, 255, 255)))
        self.assertEqual(self.run_compare(pbm, pgm).returncode, 0)
        self.assertEqual(self.run_compare(pgm, ppm).returncode, 0)

    def test_plain_and_binary_formats_match(self):
        plain = self.write('plain.pgm', b'P2\n# comment\n2 1\n15\n0 15\n')
        binary = self.write('binary.pgm', b'P5\n2 1\n255\n\x00\xff')
        self.assertEqual(self.run_compare(plain, binary).returncode, 0)
        ascii_pbm = self.write('plain.pbm', b'P1\n2 1\n1 0\n')
        self.assertEqual(self.run_compare(ascii_pbm, binary).returncode, 0)

    def test_pbm_row_padding(self):
        pbm = self.write('row.pbm', b'P4\n3 2\n\xa0\x40')
        pgm = self.write('row.pgm', b'P5\n3 2\n255\n'
                         + bytes((0, 255, 0, 255, 0, 255)))
        self.assertEqual(self.run_compare(pbm, pgm).returncode, 0)

    def test_sixteen_bit_samples(self):
        a = self.write('16bit.pgm', b'P5\n2 1\n65535\n'
                       + bytes((0, 0, 255, 255)))
        b = self.write('8bit.pgm', b'P5\n2 1\n255\n\x00\xff')
        self.assertEqual(self.run_compare(a, b).returncode, 0)

    def test_nonmatching_pixel_rejected(self):
        a = self.write('a.pgm', b'P5\n2 1\n255\n\x00\xff')
        b = self.write('b.pgm', b'P5\n2 1\n255\n\x00\xfe')
        result = self.run_compare(a, b)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('(1,0)', result.stderr)

    def test_dimensions_rejected(self):
        a = self.write('a.pgm', b'P5\n2 1\n255\n\x00\xff')
        b = self.write('b.pgm', b'P5\n1 2\n255\n\x00\xff')
        self.assertNotEqual(self.run_compare(a, b).returncode, 0)

    def test_alpha_checked_before_masking(self):
        a = self.write('a.ppm', b'P6\n1 1\n255\n\x00\x00\x00')
        b = self.write('b.ppm', b'P6\n1 1\n255\n\xff\xff\xff')
        alpha_a = self.write('alpha_a.pgm', b'P5\n1 1\n255\n\x00')
        alpha_b = self.write('alpha_b.pgm', b'P5\n1 1\n255\n\xff')
        result = self.run_compare(a, b, '--alpha', alpha_a, alpha_b, '--mask')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('alpha differs', result.stderr)

    def test_only_fully_transparent_pixels_are_masked(self):
        a = self.write('a.ppm', b'P6\n2 1\n255\n' + bytes((0, 0, 0, 0, 0, 0)))
        b = self.write('b.ppm', b'P6\n2 1\n255\n' + bytes((255, 1, 9, 0, 0, 1)))
        alpha_a = self.write('alpha_a.pgm', b'P5\n2 1\n255\n\x00\x80')
        alpha_b = self.write('alpha_b.pgm', b'P5\n2 1\n255\n\x00\x80')
        result = self.run_compare(a, b, '--alpha', alpha_a, alpha_b, '--mask')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('(1,0)', result.stderr)
        opaque_only = self.write('alpha0.pgm', b'P5\n2 1\n255\n\x00\x00')
        result = self.run_compare(a, b, '--alpha', opaque_only, opaque_only,
                                  '--mask')
        self.assertEqual(result.returncode, 0)
        self.assertNotEqual(self.run_compare(a, b).returncode, 0)

    def test_malformed_input_is_rejected(self):
        data = [b'P5\n2 1\n255\n\x00',
                b'P4\n9 1\n\xff',
                b'P6\n1 1\n255\n\x00\x00\x00\x00',
                b'P5\n1 1\n255\n\xff\x01',
                b'P2\n1 1\n255\n256\n',
                b'P2\n0 1\n255\n',
                b'P1\n1 1\n2\n']
        valid = self.write('valid.pgm', b'P5\n1 1\n255\n\x00')
        for index, contents in enumerate(data):
            with self.subTest(index=index):
                invalid = self.write(f'invalid{index}.pnm', contents)
                self.assertNotEqual(self.run_compare(valid, invalid).returncode,
                                    0)

    def test_grayscale_alpha_required(self):
        a = self.write('a.pgm', b'P5\n1 1\n255\n\x00')
        b = self.write('b.ppm', b'P6\n1 1\n255\n\x00\x00\x00')
        wrong = self.write('wrong.ppm', b'P6\n1 1\n255\n\x00\x01\x00')
        with self.assertRaises(PnmError):
            compare(read_pnm(a), read_pnm(wrong), alpha=True)
        compare(read_pnm(a), read_pnm(b), alpha=True)


if __name__ == '__main__':
    unittest.main()

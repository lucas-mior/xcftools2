#!/usr/bin/env python3
"""Regression checks for bounded RLE and Zlib tile decoding."""

import gzip
import os
import pathlib
import struct
import subprocess
import sys
import tempfile
import zlib


ROOT = pathlib.Path(__file__).resolve().parent.parent
BIN_DIR = pathlib.Path(os.environ.get("XCFTOOLS_BIN_DIR", str(ROOT / "bin")))
BINARY = BIN_DIR / "xcf2png"
SOURCES = ROOT / "test" / "source"


def convert(data, output_directory, case):
    input_path = output_directory / (case + ".xcf")
    output_path = output_directory / (case + ".png")
    input_path.write_bytes(data)
    return subprocess.run(
        [str(BINARY), "-o", str(output_path), str(input_path)],
        capture_output=True,
        text=True,
        timeout=15,
        check=False,
    )


def verify(data, output_directory, case, expected):
    result = convert(data, output_directory, case)
    if result.returncode != expected:
        raise AssertionError(
            f"{case}: expected exit {expected}, got {result.returncode}: "
            f"{result.stderr}"
        )
    if expected == 125 and "Corrupted or" not in result.stderr:
        raise AssertionError(f"{case}: missing malformed-XCF diagnosis")
    print(f"PASS {case}")


def main():
    zlib_data = gzip.decompress((SOURCES / "zlib.xcf.gz").read_bytes())
    rle_data = gzip.decompress((SOURCES / "tiletest.xcf.gz").read_bytes())
    zlib_offset = zlib_data.index(b"\x78\x9c")
    directory_offset = zlib_data.index(struct.pack(">I", zlib_offset))
    expected = len(zlib.decompressobj().decompress(zlib_data[zlib_offset:]))
    if expected != 12288:
        raise AssertionError("unexpected Zlib fixture layout")
    zlib_stream = zlib.decompressobj()
    zlib_stream.decompress(zlib_data[zlib_offset:])
    stream_size = len(zlib_data) - zlib_offset - len(zlib_stream.unused_data)

    # This fixture's first tile directory is at byte 387.
    rle_directory_offset = 387
    if struct.unpack_from(">I", rle_data, rle_directory_offset)[0] != 1021:
        raise AssertionError("unexpected RLE fixture layout")

    with tempfile.TemporaryDirectory() as tmp:
        output_directory = pathlib.Path(tmp)
        verify(zlib_data, output_directory, "valid_zlib", 0)
        verify(rle_data, output_directory, "valid_rle", 0)

        for case, payload in (
            ("short_zlib", zlib.compress(b"\x00")),
            ("oversized_zlib", zlib.compress(b"\x00" * (expected + 1))),
            ("invalid_zlib_header", b"\x00\x00"),
        ):
            changed = bytearray(zlib_data)
            changed[zlib_offset : zlib_offset + len(payload)] = payload
            verify(changed, output_directory, case, 125)

        changed = bytearray(zlib_data)
        struct.pack_into(">I", changed, directory_offset, len(zlib_data) + 100)
        verify(changed, output_directory, "invalid_zlib_offset", 125)
        verify(
            zlib_data[: zlib_offset + stream_size - 1],
            output_directory,
            "truncated_zlib_stream",
            125,
        )

        for case, stream in (
            ("truncated_rle_literal", b"\x80\x00\x40\x01"),
            ("truncated_rle_repeat", b"\x00"),
            ("truncated_rle_count", b"\x80\x00"),
            ("zero_length_rle_run", b"\x80\x00\x00"),
            ("overlong_rle_run", b"\x7f\xff\xff\x01"),
        ):
            changed = bytearray(rle_data)
            struct.pack_into(">I", changed, rle_directory_offset, len(changed))
            changed.extend(stream)
            verify(changed, output_directory, case, 125)


if __name__ == "__main__":
    sys.exit(main())

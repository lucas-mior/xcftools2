#!/usr/bin/env python3
"""Regression tests for version-dependent XCF layer-mode decoding."""

import gzip
import pathlib
import struct
import subprocess
import tempfile


ROOT = pathlib.Path(__file__).resolve().parent.parent
XCFINFO = ROOT / "bin" / "xcfinfo"
XCF2PNG = ROOT / "bin" / "xcf2png"


def change_mode(data, value):
    result = bytearray(data)
    version = int(data[10:13]) if data[9:10] == b"v" else 0
    pointer_size = 8 if version >= 11 else 4
    offset = 14 + 12 + (4 if version >= 4 else 0)
    while True:
        kind, length = struct.unpack_from(">II", result, offset)
        offset += 8 + length
        if kind == 0:
            break
    layer = int.from_bytes(result[offset : offset + pointer_size], "big")
    name_length = struct.unpack_from(">I", result, layer + 12)[0]
    offset = layer + 16 + name_length
    while True:
        kind, length = struct.unpack_from(">II", result, offset)
        if kind == 7 and length == 4:
            struct.pack_into(">I", result, offset + 8, value)
            return bytes(result)
        if kind == 0:
            raise AssertionError("XCF fixture is missing a layer mode")
        offset += 8 + length


def run(binary, data, directory):
    source = directory / "layer-mode.xcf"
    source.write_bytes(data)
    command = [str(binary), str(source)]
    if binary == XCF2PNG:
        command = [str(binary), "-o", str(directory / "result.png"), str(source)]
    return subprocess.run(command, capture_output=True, text=True, timeout=30)


def verify_name(data, mode, expected, directory):
    result = run(XCFINFO, change_mode(data, mode), directory)
    if result.returncode != 0 or f" {expected} |" not in result.stdout:
        raise AssertionError(
            f"mode {mode}: expected {expected}: {result.stdout} {result.stderr}"
        )
    print(f"PASS mode {mode}: {expected}")


def main():
    modern = gzip.decompress((ROOT / "test/source/wide-pointers.xcf.gz").read_bytes())
    legacy = gzip.decompress((ROOT / "test/source/zlib.xcf.gz").read_bytes())
    with tempfile.TemporaryDirectory() as temp:
        directory = pathlib.Path(temp)
        for mode, expected in (
            (23, "Overlay"),
            (24, "Hue (LCH)"),
            (25, "Chroma (LCH)"),
            (26, "Color (LCH)"),
            (27, "Lightness (LCH)"),
            (28, "Normal"),
            (30, "Multiply"),
            (45, "Soft light"),
            (61, "Pass through"),
        ):
            verify_name(modern, mode, expected, directory)
        for mode, expected in ((23, "Erase"), (24, "Replace"), (25, "AntiErase")):
            verify_name(legacy, mode, expected, directory)
        sample = ROOT.joinpath("input.xcf").read_bytes()
        result = run(XCF2PNG, sample, directory)
        if result.returncode != 0 or not directory.joinpath("result.png").exists():
            raise AssertionError(f"modern Normal mode failed: {result.stderr}")
        print("PASS XCF 22 with Normal mode 28")
        for mode, name in ((23, "Overlay"), (30, "Multiply")):
            result = run(XCF2PNG, change_mode(sample, mode), directory)
            if result.returncode != 123 or f"'{name}' layer mode" not in result.stderr:
                raise AssertionError(f"modern mode {mode} was misrendered: {result.stderr}")
            print(f"PASS unsupported modern mode {mode}: {name}")


if __name__ == "__main__":
    main()

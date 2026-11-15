#!/usr/bin/env python3
"""Regression tests for XCF pointer and layer-path bounds."""

import gzip
import os
import pathlib
import struct
import subprocess
import sys
import tempfile


ROOT = pathlib.Path(__file__).resolve().parent.parent
BIN_DIR = pathlib.Path(os.environ.get("XCFTOOLS_BIN_DIR", str(ROOT / "bin")))
XCFINFO = BIN_DIR / "xcfinfo"
XCF2PNG = BIN_DIR / "xcf2png"
SOURCES = ROOT / "test" / "source"


def read_fixture(name):
    return gzip.decompress((SOURCES / name).read_bytes())


def properties(data, offset):
    while True:
        kind, length = struct.unpack_from(">II", data, offset)
        yield offset, kind, length
        offset += 8 + length
        if kind == 0:
            return


def layer_locations(data):
    version = int(data[10:13]) if data[9:10] == b"v" else 0
    pointer_size = 8 if version >= 11 else 4
    offset = 14 + 12 + (4 if version >= 4 else 0)
    for offset, kind, length in properties(data, offset):
        pass
    offset += 8 + length
    layers = []
    while True:
        layer = int.from_bytes(data[offset : offset + pointer_size], "big")
        offset += pointer_size
        if layer == 0:
            return layers
        layers.append(layer)


def layer_property(data, layer, kind, length):
    name_length = struct.unpack_from(">I", data, layer + 12)[0]
    prop_start = layer + 16 + name_length
    for offset, prop_type, prop_length in properties(data, prop_start):
        if prop_type == kind and prop_length == length:
            return offset
    raise AssertionError(f"missing layer property {kind}/{length}")


def mutate_property(data, layer, original_type, original_length):
    result = bytearray(data)
    offset = layer_property(data, layer, original_type, original_length)
    struct.pack_into(">I", result, offset, 30)  # PROP_ITEM_PATH
    return bytes(result)


def minimal_xcf(version, pointer_bytes, add_property=False):
    return (
        f"gimp xcf v{version:03d}".encode("ascii")
        + b"\x00"
        + struct.pack(">IIII", 1, 1, 0, 150)
        + (struct.pack(">III", 127, 4, 0) if add_property else b"")
        + struct.pack(">II", 0, 0)
        + pointer_bytes
    )


def verify(binary, data, directory, case, expected, diagnosis=None):
    source = directory / (case + ".xcf")
    source.write_bytes(data)
    command = [str(binary), str(source)]
    if binary == XCF2PNG:
        command = [str(binary), "-o", str(directory / (case + ".png")), str(source)]
    result = subprocess.run(command, capture_output=True, text=True, timeout=15)
    if result.returncode != expected:
        raise AssertionError(
            f"{case}: expected exit {expected}, got {result.returncode}: "
            f"{result.stderr}"
        )
    if diagnosis is not None and diagnosis not in result.stderr:
        raise AssertionError(f"{case}: missing diagnostic {diagnosis}: {result.stderr}")
    print(f"PASS {case}")
    return result.stdout


def main():
    wide = read_fixture("wide-pointers.xcf.gz")
    zlib_data = read_fixture("zlib.xcf.gz")
    two_layers = read_fixture("comptest.xcf.gz")
    assert len(layer_locations(wide)) == 1
    assert len(layer_locations(zlib_data)) == 1
    assert len(layer_locations(two_layers)) == 2

    with tempfile.TemporaryDirectory() as path:
        directory = pathlib.Path(path)
        verify(XCFINFO, wide, directory, "valid_v11", 0)
        verify(XCFINFO, zlib_data, directory, "valid_v8", 0)
        verify(XCF2PNG, wide, directory, "valid_v11_png", 0)
        verify(XCF2PNG, zlib_data, directory, "valid_v8_png", 0)
        verify(XCFINFO, minimal_xcf(11, b"\x00" * 8), directory, "empty_v11", 0)
        verify(XCFINFO, minimal_xcf(8, b"\x00" * 4), directory, "empty_v8", 0)

        verify(
            XCFINFO,
            minimal_xcf(11, b"\x00" * 4),
            directory,
            "short_v11_pointer",
            125,
            "(xcfOffset)",
        )
        verify(
            XCFINFO,
            minimal_xcf(11, b"\x00" * 7),
            directory,
            "seven_byte_v11_pointer",
            125,
            "(xcfOffset)",
        )
        verify(
            XCFINFO,
            minimal_xcf(8, b"\x00" * 3, add_property=True),
            directory,
            "short_v8_pointer",
            125,
            "(xcfOffset)",
        )

        for label, fixture in (("v11", wide), ("v8", zlib_data)):
            layer = layer_locations(fixture)[0]
            bad_parent = mutate_property(fixture, layer, 15, 8)
            verify(
                XCFINFO, bad_parent, directory, label + "_no_parent", 125,
                "No parent for layer",
            )
            verify(
                XCF2PNG, bad_parent, directory, label + "_no_parent_png", 0,
            )
            empty_path = mutate_property(fixture, layer, 2, 0)
            verify(
                XCFINFO, empty_path, directory, label + "_empty_path", 125,
                "Short item path",
            )

        nested = bytearray(two_layers)
        nested[:14] = b"gimp xcf v003\x00"
        second_layer = layer_locations(nested)[-1]
        nested = mutate_property(nested, second_layer, 15, 8)
        output = verify(XCFINFO, nested, directory, "valid_group_path", 0)
        if "|Partially transparent|Background" not in output:
            raise AssertionError("valid group path was not printed correctly")


if __name__ == "__main__":
    sys.exit(main())

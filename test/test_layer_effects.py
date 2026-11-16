#!/usr/bin/env python3
"""Regression tests for modern XCF layer effects and their effect masks."""

import pathlib
import struct
import subprocess
import tempfile
import zlib


ROOT = pathlib.Path(__file__).resolve().parent.parent
XCFINFO = ROOT / "bin" / "xcfinfo"
XCF2PNG = ROOT / "bin" / "xcf2png"
SAMPLE = ROOT / "input.xcf"


def number(data, offset, size=4):
    return int.from_bytes(data[offset : offset + size], "big")


def xcf_string(data, offset):
    length = number(data, offset)
    return data[offset + 4 : offset + 4 + length - 1], offset + 4 + length


def property_end(data, offset):
    while True:
        kind = number(data, offset)
        length = number(data, offset + 4)
        offset += 8 + length
        if kind == 0:
            return offset


def get_effect(data):
    version = int(data[10:13])
    assert version >= 20
    pointer_size = 8 if version >= 11 else 4
    header = 14 + 12 + (4 if version >= 4 else 0)
    pointer = property_end(data, header)
    while True:
        layer = number(data, pointer, pointer_size)
        pointer += pointer_size
        if layer == 0:
            raise AssertionError("fixture does not contain a drop shadow")
        _, after = xcf_string(data, layer + 12)
        after = property_end(data, after)
        effect_pointer = after + 2 * pointer_size
        effect = number(data, effect_pointer, pointer_size)
        while effect:
            _, after = xcf_string(data, effect)
            _, after = xcf_string(data, after)
            operation, after = xcf_string(data, after)
            if version >= 22:
                _, after = xcf_string(data, after)
            if operation == b"gegl:dropshadow":
                return effect, after, property_end(data, after), pointer_size
            effect_pointer += pointer_size
            effect = number(data, effect_pointer, pointer_size)


def change_effect_property(data, kind, value):
    _, props, _, _ = get_effect(data)
    result = bytearray(data)
    while True:
        current = number(data, props)
        length = number(data, props + 4)
        if current == kind:
            assert length == 4
            struct.pack_into(">I", result, props + 8, value)
            return bytes(result)
        if current == 0:
            raise AssertionError(f"missing effect property {kind}")
        props += 8 + length


def change_argument(data, name, value):
    _, at, _, _ = get_effect(data)
    result = bytearray(data)
    while True:
        kind = number(data, at)
        length = number(data, at + 4)
        if kind == 45:
            argument, after = xcf_string(data, at + 8)
            if argument == name.encode("ascii"):
                assert number(data, after) == 3
                assert after + 8 == at + 8 + length
                struct.pack_into(">f", result, after + 4, value)
                return bytes(result)
        if kind == 0:
            raise AssertionError(f"missing effect argument {name}")
        at += 8 + length


def red_effect_color(data):
    _, at, _, _ = get_effect(data)
    result = bytearray(data)
    while True:
        kind = number(data, at)
        length = number(data, at + 4)
        if kind == 45:
            argument, after = xcf_string(data, at + 8)
            if argument == b"color":
                assert number(data, after) == 8
                format_name, color_start = xcf_string(data, after + 4)
                assert format_name == b"HSV float"
                assert number(data, color_start) == 12
                struct.pack_into("<f", result, color_start + 8, 1.0)
                return bytes(result)
        if kind == 0:
            raise AssertionError("missing effect color")
        at += 8 + length


def white_effect_mask(data):
    _, _, after, pointer_size = get_effect(data)
    channel = number(data, after, pointer_size)
    if channel == 0:
        raise AssertionError("effect mask is missing")
    width, height = struct.unpack_from(">II", data, channel)
    _, props = xcf_string(data, channel + 8)
    hierarchy = number(data, property_end(data, props), pointer_size)
    level = number(data, hierarchy + 12, pointer_size)
    tilesx = (width + 63) // 64
    result = bytearray(data)
    # The 4 full RLE tiles around the shadow are uniform black in this fixture.
    for tile_y in (7, 8):
        for tile_x in (11, 12):
            idx = tile_y * tilesx + tile_x
            tile_offset = number(data, level + 8 + idx * pointer_size,
                                 pointer_size)
            if data[tile_offset : tile_offset + 4] != b"\x7f\x10\x00\x00":
                raise AssertionError("fixture mask RLE encoding changed")
            result[tile_offset + 3] = 255
    return bytes(result)


def png_pixel(path, x, y):
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise AssertionError("not a PNG")
    pointer = 8
    compressed = bytearray()
    while pointer < len(data):
        length = number(data, pointer)
        kind = data[pointer + 4 : pointer + 8]
        payload = data[pointer + 8 : pointer + 8 + length]
        if kind == b"IHDR":
            width, height, depth, color = struct.unpack_from(">IIBB", payload)
            assert depth == 8 and color == 6
        if kind == b"IDAT":
            compressed.extend(payload)
        pointer += length + 12
        if kind == b"IEND":
            break
    assert 0 <= x < width and 0 <= y < height
    decoded = zlib.decompress(compressed)
    stride = width * 4
    previous = bytearray(stride)
    offset = 0
    for row in range(y + 1):
        mode = decoded[offset]
        scan = bytearray(decoded[offset + 1 : offset + 1 + stride])
        offset += stride + 1
        for i in range(stride):
            left = scan[i - 4] if i >= 4 else 0
            above = previous[i]
            upper_left = previous[i - 4] if i >= 4 else 0
            if mode == 1:
                scan[i] = (scan[i] + left) & 255
            elif mode == 2:
                scan[i] = (scan[i] + above) & 255
            elif mode == 3:
                scan[i] = (scan[i] + ((left + above) // 2)) & 255
            elif mode == 4:
                p = left + above - upper_left
                a, b, c = abs(p - left), abs(p - above), abs(p - upper_left)
                predictor = left if a <= b and a <= c else above if b <= c else upper_left
                scan[i] = (scan[i] + predictor) & 255
            elif mode != 0:
                raise AssertionError(f"PNG filter {mode} unsupported")
        previous = scan
    return tuple(previous[x * 4 : x * 4 + 4])


def convert(data, directory, name, layer=True):
    source = directory / (name + ".xcf")
    output = directory / (name + ".png")
    source.write_bytes(data)
    command = [str(XCF2PNG), "-A", "-S", "128x128", "-O", "700,448",
               "-o", str(output), str(source)]
    if layer:
        command.append("(3)")
    result = subprocess.run(command, text=True, capture_output=True, timeout=40)
    return result, output


def main():
    source = SAMPLE.read_bytes()
    effect, props, after, size = get_effect(source)
    assert effect and props and after and size == 8
    with tempfile.TemporaryDirectory() as temp:
        directory = pathlib.Path(temp)
        result = subprocess.run([str(XCFINFO), str(SAMPLE)], capture_output=True,
                                text=True, timeout=20)
        assert result.returncode == 0, result.stderr
        assert "Drop Shadow (gegl:dropshadow)/mask" in result.stdout
        print("PASS effect metadata and mask recognition")

        result, black = convert(source, directory, "black")
        assert result.returncode == 0, result.stderr
        assert png_pixel(black, 10, 36)[3] == 0
        print("PASS black effect mask blocks drop shadow")

        white_data = white_effect_mask(source)
        result, white = convert(white_data, directory, "white")
        assert result.returncode == 0, result.stderr
        assert png_pixel(white, 10, 36)[3] > 0
        print("PASS white effect mask renders outside the source layer")

        red_data = red_effect_color(white_data)
        result, red = convert(red_data, directory, "red")
        assert result.returncode == 0, result.stderr
        red_pixel = png_pixel(red, 10, 36)
        assert red_pixel[0] > 0 and red_pixel[1] == red_pixel[2] == 0
        assert red_pixel[3] > 0
        print("PASS GEGL HSV color parameter changes shadow color")

        no_opacity = change_argument(white_data, "opacity", 0.0)
        result, transparent = convert(no_opacity, directory, "transparent")
        assert result.returncode == 0, result.stderr
        assert png_pixel(transparent, 10, 36)[3] == 0
        print("PASS GEGL shadow-opacity parameter is respected")

        shifted = change_argument(white_data, "x", 20.0)
        result, shifted_png = convert(shifted, directory, "shifted")
        assert result.returncode == 0, result.stderr
        assert png_pixel(shifted_png, 10, 36)[3] == 0
        print("PASS GEGL horizontal offset moves the shadow")

        blurred = change_argument(white_data, "radius", 3.0)
        result, blur_png = convert(blurred, directory, "blurred")
        assert result.returncode == 0, result.stderr
        assert blur_png.read_bytes() != white.read_bytes()
        print("PASS GEGL blur radius changes the shadow")

        hidden = change_effect_property(white_data, 8, 0)
        result, invisible = convert(hidden, directory, "invisible")
        assert result.returncode == 0, result.stderr
        assert png_pixel(invisible, 10, 36)[3] == 0
        print("PASS disabled effect does not render")

        zero_mask = bytearray(white_data)
        _, _, after, pointer_size = get_effect(zero_mask)
        channel = number(zero_mask, after, pointer_size)
        _, at = xcf_string(zero_mask, channel + 8)
        while number(zero_mask, at) != 0:
            kind = number(zero_mask, at)
            length = number(zero_mask, at + 4)
            if kind == 33:
                struct.pack_into(">I", zero_mask, at + 8, 0)
                break
            at += 8 + length
        result, zero = convert(zero_mask, directory, "mask-zero")
        assert result.returncode == 0, result.stderr
        assert png_pixel(zero, 10, 36)[3] == 0
        print("PASS effect-mask channel opacity is respected")

        opaque_mask = bytearray(white_data)
        struct.pack_into(">I", opaque_mask, at + 8, 0x3f800000)
        result, mask_full = convert(opaque_mask, directory, "mask-full")
        assert result.returncode == 0, result.stderr
        assert png_pixel(mask_full, 10, 36)[3] > png_pixel(white, 10, 36)[3]
        print("PASS mask opacity scales the rendered shadow")

        unknown = bytearray(white_data)
        op_at = unknown.index(b"gegl:dropshadow\x00", effect)
        unknown[op_at] = ord("X")
        result, _ = convert(unknown, directory, "unknown")
        assert result.returncode != 0
        assert "Unsupported layer effect" in result.stderr, result.stderr
        print("PASS unsupported effects report an explicit error")


if __name__ == "__main__":
    main()

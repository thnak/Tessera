#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Writes mask_quads.png, the alpha-mask fixture: 8x8 RGBA. The left half is black (so a luminance
reading would hide it): opaque on top, alpha 128 below. The right half is white with alpha 0."""

import pathlib
import struct
import zlib


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def main():
    rows = b""
    for y in range(8):
        left = bytes((0, 0, 0, 255 if y < 4 else 128))
        rows += b"\0" + left * 4 + bytes((255, 255, 255, 0)) * 4
    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 8, 8, 8, 6, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))
    pathlib.Path(__file__).with_name("mask_quads.png").write_bytes(png)


if __name__ == "__main__":
    main()

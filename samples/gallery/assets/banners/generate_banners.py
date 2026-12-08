# SPDX-License-Identifier: MIT
"""Writes the twelve original BannerCalendar sample banners (banner-01.png ... banner-12.png).

Pure Python (zlib only), deterministic: a vertical sky gradient, a sun or moon disc, two sine hills and a
seasonal scatter (snow, blossom, leaves). No third-party artwork. Run: python generate_banners.py [out-dir]
"""
import math
import struct
import sys
import zlib
from pathlib import Path

W, H = 192, 64

# (sky top, sky bottom, disc colour, hill 1, hill 2, scatter colour, scatter kind)
THEMES = [
    ((20, 40, 90), (140, 175, 220), (235, 240, 250), (235, 240, 248), (190, 205, 225), (255, 255, 255), "snow"),
    ((45, 40, 100), (170, 150, 210), (245, 235, 225), (215, 220, 240), (160, 170, 205), (255, 255, 255), "snow"),
    ((80, 150, 210), (200, 230, 240), (255, 235, 150), (140, 200, 140), (90, 170, 110), (250, 190, 210), "blossom"),
    ((90, 170, 225), (215, 238, 245), (255, 230, 140), (120, 200, 120), (70, 160, 90), (255, 255, 255), "blossom"),
    ((70, 160, 230), (190, 230, 245), (255, 225, 120), (100, 190, 100), (60, 150, 80), (250, 225, 90), "blossom"),
    ((40, 140, 235), (160, 220, 245), (255, 220, 90), (90, 185, 95), (50, 140, 70), (255, 255, 255), "none"),
    ((30, 130, 235), (150, 215, 245), (255, 214, 80), (240, 200, 120), (210, 170, 95), (255, 255, 255), "none"),
    ((35, 125, 225), (170, 220, 240), (255, 210, 80), (225, 195, 120), (200, 160, 90), (255, 255, 255), "none"),
    ((70, 120, 190), (230, 200, 160), (255, 190, 90), (200, 150, 70), (160, 105, 55), (220, 110, 40), "leaves"),
    ((60, 70, 140), (240, 170, 110), (255, 170, 80), (170, 105, 55), (125, 75, 45), (225, 90, 35), "leaves"),
    ((35, 45, 100), (150, 150, 190), (235, 235, 245), (120, 120, 150), (85, 90, 120), (235, 235, 245), "snow"),
    ((15, 30, 80), (110, 140, 195), (240, 240, 250), (225, 232, 245), (175, 190, 215), (255, 255, 255), "snow"),
]


def mix(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))


def banner(index):
    top, bottom, disc, hill1, hill2, scatter, kind = THEMES[index]
    rows = []
    cx = 28 + index * 12
    cy = 18 + int(6 * math.sin(index))
    for y in range(H):
        row = bytearray([0])
        for x in range(W):
            colour = mix(top, bottom, y / (H - 1))
            if (x - cx) ** 2 + (y - cy) ** 2 <= 10 ** 2:
                colour = disc
            h1 = 40 + 7 * math.sin(x / 19.0 + index)
            h2 = 49 + 5 * math.sin(x / 11.0 + index * 2)
            if y >= h1:
                colour = hill1
            if y >= h2:
                colour = hill2
            if kind != "none" and (x * 37 + y * 91 + index * 13) % 53 == 0 and y < (h2 if kind == "leaves" else H):
                colour = scatter
            row.extend(colour)
        rows.append(bytes(row))
    raw = b"".join(rows)

    def chunk(tag, data):
        body = tag + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)

    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(raw, 9))
        + chunk(b"IEND", b"")
    )


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent
    for i in range(12):
        (out / f"banner-{i + 1:02d}.png").write_bytes(banner(i))


if __name__ == "__main__":
    main()

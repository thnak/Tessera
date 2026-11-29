#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Build and capture the `tessera new --template settings` scaffold (issue #1071).

The `new_project_compile` ctest proves the scaffold only through tessera_codegen. This lane goes the
rest of the way a new user does: scaffold, configure against a Tessera checkout (route B,
-DTESSERA_SOURCE_DIR), build the app, run `--capture` (one windowless frame, lavapipe in CI) and
compare the PNG with tests/golden/new_project/settings.png. Goldens come from lavapipe only.

    python3 -B scripts/ci/new_project_capture.py --tessera build/ci/src/harness/tessera_harness_cli \
        --work build/new-project-lane [--update] [--allow-skip]

Exit 0 on a match (or on an app-reported skip with --allow-skip), 1 on any failure.
"""

from __future__ import annotations

import argparse
import shutil
import struct
import subprocess
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GOLDEN = ROOT / "tests" / "golden" / "new_project" / "settings.png"
FONT = ROOT / "tests" / "fixtures" / "fonts" / "NotoSans-Regular.ttf"
# Matches the batched2d_overlay_golden entry in tests/golden/tolerance.json: lavapipe builds differ
# in the last bit across distro versions, so a per-channel delta of 1 on 0.1% of pixels is allowed.
TOLERANCE = 1
MAX_MISMATCH = 0.001


def decode_png(data: bytes) -> tuple[int, int, bytes]:
    """Decodes an 8-bit RGBA, non-interlaced PNG (what the framework encoder writes)."""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    pos, idat, width, height = 8, b"", 0, 0
    while pos < len(data):
        (length,) = struct.unpack(">I", data[pos : pos + 4])
        kind = data[pos + 4 : pos + 8]
        body = data[pos + 8 : pos + 8 + length]
        if kind == b"IHDR":
            width, height, depth, color, _, _, interlace = struct.unpack(">IIBBBBB", body)
            if (depth, color, interlace) != (8, 6, 0):
                raise ValueError("expected 8-bit RGBA non-interlaced PNG")
        elif kind == b"IDAT":
            idat += body
        pos += 12 + length
    raw = zlib.decompress(idat)
    stride = width * 4
    out = bytearray()
    prev = bytearray(stride)
    for row in range(height):
        base = row * (stride + 1)
        ftype, line = raw[base], bytearray(raw[base + 1 : base + 1 + stride])
        for i in range(stride):
            a = line[i - 4] if i >= 4 else 0
            b = prev[i]
            c = prev[i - 4] if i >= 4 else 0
            if ftype == 1:
                line[i] = (line[i] + a) & 255
            elif ftype == 2:
                line[i] = (line[i] + b) & 255
            elif ftype == 3:
                line[i] = (line[i] + ((a + b) >> 1)) & 255
            elif ftype == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pred = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
                line[i] = (line[i] + pred) & 255
        out += line
        prev = line
    return width, height, bytes(out)


def mismatch(actual: bytes, golden: bytes) -> float:
    """Fraction of pixels with a channel delta above TOLERANCE."""
    count = len(actual) // 4
    bad = 0
    for p in range(count):
        o = p * 4
        if any(abs(actual[o + k] - golden[o + k]) > TOLERANCE for k in range(4)):
            bad += 1
    return bad / count


def run(cmd: list[str], cwd: Path | None = None) -> str:
    print("+", " ".join(cmd), flush=True)
    result = subprocess.run(cmd, cwd=cwd, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    sys.stdout.write(result.stdout)
    if result.returncode != 0:
        raise SystemExit(f"FAIL: {cmd[0]} exited {result.returncode}")
    return result.stdout


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--tessera", required=True, help="the tessera CLI binary (tessera_harness_cli)")
    parser.add_argument("--work", required=True, help="scratch directory (removed first)")
    parser.add_argument("--update", action="store_true", help="write the golden instead of comparing")
    parser.add_argument("--allow-skip", action="store_true", help="exit 0 when no Vulkan device exists")
    parser.add_argument("--jobs", default="4")
    args = parser.parse_args()

    work = Path(args.work).resolve()
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)
    project = work / "settings-app"
    run([str(Path(args.tessera).resolve()), "new", str(project), "--template", "settings"])

    # The scaffold ships no font (licensed third-party asset); the lane supplies the test fixture.
    fonts = project / "assets" / "fonts"
    fonts.mkdir(parents=True, exist_ok=True)
    shutil.copy(FONT, fonts / "NotoSans-Regular.ttf")

    build = project / "build"
    run(["cmake", "-S", str(project), "-B", str(build), "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
         f"-DTESSERA_SOURCE_DIR={ROOT}"])
    # Only the app: the framework checkout also carries samples and tools this lane does not need.
    run(["cmake", "--build", str(build), "--target", "settings-app", "-j", args.jobs])

    exe = next((p for p in (build / "settings-app", build / "settings-app.exe") if p.exists()), None)
    if exe is None:
        print("FAIL: settings-app was not built")
        return 1
    shot = work / "settings.png"
    # Run from the project root: main.cpp resolves the library sheets and the font relative to it.
    output = run([str(exe), "--capture", str(shot)], cwd=project)
    if not shot.exists():
        if "skipped" in output and args.allow_skip:
            print("SKIP: no Vulkan device")
            return 0
        print("FAIL: no capture was written")
        return 1

    if args.update:
        GOLDEN.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(shot, GOLDEN)
        print(f"updated {GOLDEN}")
        return 0
    if not GOLDEN.exists():
        print(f"FAIL: missing golden {GOLDEN} (run with --update on lavapipe)")
        return 1
    aw, ah, actual = decode_png(shot.read_bytes())
    gw, gh, golden = decode_png(GOLDEN.read_bytes())
    if (aw, ah) != (gw, gh):
        print(f"FAIL: size {aw}x{ah} != golden {gw}x{gh}")
        return 1
    fraction = mismatch(actual, golden)
    print(f"mismatch {fraction:.6f} (limit {MAX_MISMATCH}, tolerance {TOLERANCE})")
    if fraction > MAX_MISMATCH:
        print(f"FAIL: capture differs; compare {shot} with {GOLDEN}")
        return 1
    print("new_project_capture: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())

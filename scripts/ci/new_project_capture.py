#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Build and capture the `tessera new --template settings` scaffold (issue #1071).

The `new_project_compile` ctest proves the scaffold only through tessera_codegen. This lane goes the
rest of the way a new user does: scaffold, configure against a Tessera checkout (route B,
-DTESSERA_SOURCE_DIR), build the app, run `--capture` (one windowless frame, lavapipe in CI) and
compare the PNG with tests/golden/new_project/settings.png. Goldens come from lavapipe only.

    python3 -B scripts/ci/new_project_capture.py --tessera build/ci/src/harness/tessera_harness_cli \
        --work build/new-project-lane [--update] [--allow-skip] [--sdk-prefix DIR] [--add-on]

`--sdk-prefix` takes route A instead: the project is configured against the SDK that
`cmake --install` wrote to DIR (find_package). `--add-on` adds a package contributing a
stylesheet, an asset, a shader and a native source to the scaffold (ADR-082, issue #1137) and
checks that the generated application carries all four with no hand wiring; it replaces the golden
comparison, because the add-on stylesheet changes the frame.

Exit 0 on a match (or on an app-reported skip with --allow-skip), 1 on any failure.
"""

from __future__ import annotations

import argparse
import json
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


# What `--add-on` contributes; each value is something the built application must show.
ADD_ON_COLOR = (255, 0, 255, 255)
ADD_ON_NATIVE_LINE = "lane-addon: native source linked"
ADD_ON_ASSET_TEXT = "lane-addon-asset-marker-1137"
ADD_ON_FILES = {
    "tessera-package.json": json.dumps({
        "name": "lane.addon",
        "version": "1.0.0",
        "contributes": {
            "stylesheets": ["style/lane.css"],
            "assets": ["data/lane.txt"],
            "shaders": "shaders/manifest.json",
        },
        "native": {"sources": ["native/*.cpp"]},
    }),
    "style/lane.css": "View { border: 4px solid #ff00ff; }\n",
    "data/lane.txt": ADD_ON_ASSET_TEXT + "\n",
    "native/lane.cpp": "#include <cstdio>\nnamespace {\n"
    f'[[maybe_unused]] const int kLinked = std::puts("{ADD_ON_NATIVE_LINE}");\n'
    "} // namespace\n",
    "shaders/manifest.json": json.dumps({
        "manifestVersion": 1,
        "shaders": [{
            "name": "lane.glow",
            "stages": ["vertex", "fragment"],
            "sources": {"vulkan": ["glow.vert", "glow.frag"]},
            "vertexLayout": [{"location": 0, "format": "float2", "semantic": "position"}],
            "tests": [{"name": "glow_smoke"}],
        }],
    }),
    "shaders/glow.vert": "#version 450\nlayout(location = 0) in vec2 position;\n"
    "void main() { gl_Position = vec4(position, 0.0, 1.0); }\n",
    "shaders/glow.frag": "#version 450\nlayout(location = 0) out vec4 color;\n"
    "void main() { color = vec4(1.0); }\n",
}


def add_add_on(project: Path) -> None:
    for name, text in ADD_ON_FILES.items():
        path = project / "packages" / "lane-addon" / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8", newline="\n")
    config_path = project / "tessera.json"
    config = json.loads(config_path.read_text(encoding="utf-8"))
    config.setdefault("packages", []).append({"name": "lane.addon", "root": "packages/lane-addon"})
    config_path.write_text(json.dumps(config, indent=2) + "\n", encoding="utf-8", newline="\n")


def check_add_on(build: Path, exe: Path, output: str, pixels: bytes) -> int:
    failures = []
    if ADD_ON_NATIVE_LINE not in output:
        failures.append("the native source did not run")
    if ADD_ON_ASSET_TEXT.encode() not in exe.read_bytes():
        failures.append("the asset is not embedded in the executable")
    if not any(build.rglob("add_on_shaders/lane.glow/glow.frag.spv.inc")):
        failures.append("the shader was not compiled to SPIR-V")
    if bytes(ADD_ON_COLOR) not in (pixels[i : i + 4] for i in range(0, len(pixels), 4)):
        failures.append("the add-on stylesheet did not reach the frame")
    for failure in failures:
        print(f"FAIL: add-on: {failure}")
    if not failures:
        print("new_project_capture: add-on ok")
    return 1 if failures else 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--tessera", required=True, help="the tessera CLI binary (tessera_harness_cli)")
    parser.add_argument("--work", required=True, help="scratch directory (removed first)")
    parser.add_argument("--update", action="store_true", help="write the golden instead of comparing")
    parser.add_argument("--allow-skip", action="store_true", help="exit 0 when no Vulkan device exists")
    parser.add_argument("--jobs", default="4")
    parser.add_argument("--sdk-prefix", help="configure against an installed SDK (route A)")
    parser.add_argument("--add-on", action="store_true", help="scaffold an add-on and check it")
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

    if args.add_on:
        add_add_on(project)

    build = project / "build"
    route = (f"-DCMAKE_PREFIX_PATH={Path(args.sdk_prefix).resolve()}" if args.sdk_prefix
             else f"-DTESSERA_SOURCE_DIR={ROOT}")
    run(["cmake", "-S", str(project), "-B", str(build), "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
         route])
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

    if args.add_on:
        return check_add_on(build, exe, output, decode_png(shot.read_bytes())[2])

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

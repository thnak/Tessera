#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Build, test and capture the Notes sample app (samples/notes), the way a user of the shipped pipeline does.

samples/notes is a standalone project scaffolded by `tessera new --template settings`: it configures
against a Tessera checkout (route B, -DTESSERA_SOURCE_DIR), generates its C++ from ui/*.tsx with
tessera_codegen, and builds a native window app. This lane copies it to a scratch directory (the build
stages packages/ and generates files, and the checkout must stay clean), builds the app and its TestApp
tests, runs the tests, then runs `notes --capture` for each screen of SCREENS on lavapipe and compares each PNG with
tests/golden/notes/<screen>.png. Goldens come from lavapipe only (never a real GPU, never hand-edited).

    python3 -B scripts/ci/notes_app_lane.py --work build/notes-lane [--update] [--allow-skip] [--jobs N]

Exit 0 on success (or on an app-reported skip with --allow-skip), 1 on any failure.
"""

from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
from new_project_capture import FONT, MAX_MISMATCH, TOLERANCE, decode_png, mismatch, run  # noqa: E402

SAMPLE = ROOT / "samples" / "notes"
GOLDEN_DIR = ROOT / "tests" / "golden" / "notes"
# One entry per screen: the golden's name and the `notes` arguments that produce it.
SCREENS = {
    "list": ["--seed"],
    "editor": ["--seed", "--open", "13"],
    "settings": ["--route", "/settings", "--theme", "dark", "--lang", "vi"],
    "sidebar_tags": ["--seed", "--tag", "work"],
    "bulk": ["--seed", "--check", "3"],
    "trash": ["--seed", "--route", "/trash"],
    "search": ["--seed", "--query", "release"],
    "dark_vi": ["--seed", "--theme", "dark", "--lang", "vi"],
    "narrow": ["--seed", "--width", "420", "--height", "700"],
    "narrow_editor": ["--seed", "--open", "13", "--width", "420", "--height", "700"],
}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--work", required=True, help="scratch directory (removed first)")
    parser.add_argument("--update", action="store_true", help="write the goldens instead of comparing")
    parser.add_argument("--allow-skip", action="store_true", help="exit 0 when no Vulkan device exists")
    parser.add_argument("--jobs", default="4")
    args = parser.parse_args()

    work = Path(args.work).resolve()
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)
    project = work / "notes"
    shutil.copytree(SAMPLE, project, ignore=shutil.ignore_patterns("build", "generated", "packages", "assets"))

    # The scaffold ships no font (a licensed third-party asset); the lane supplies the test fixture.
    fonts = project / "assets" / "fonts"
    fonts.mkdir(parents=True)
    shutil.copy(FONT, fonts / "NotoSans-Regular.ttf")

    build = project / "build"
    run(["cmake", "-S", str(project), "-B", str(build), "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
         f"-DTESSERA_SOURCE_DIR={ROOT}"])
    run(["cmake", "--build", str(build), "--target", "notes", "notes_model_tests",
         "notes_app_tests", "notes_screens_tests", "notes_persist_tests",
         # The development binary (docs/guides/dev-tool.md): its generated service bridge must
         # keep compiling against the app's services.
         "notes_dev", "-j", args.jobs])

    # The TestApp tests: no window, no Vulkan. They read ui/, locales/ and packages/ from the project root.
    run(["ctest", "--test-dir", str(build), "--output-on-failure"], cwd=project)

    exe = next((p for p in (build / "notes", build / "notes.exe") if p.exists()), None)
    if exe is None:
        print("FAIL: notes was not built")
        return 1

    failures = 0
    for name, extra in SCREENS.items():
        shot = work / f"{name}.png"
        output = run([str(exe), "--capture", str(shot), *extra], cwd=project)
        if not shot.exists():
            if "skipped" in output and args.allow_skip:
                print("SKIP: no Vulkan device")
                return 0
            print(f"FAIL: no capture for {name}")
            failures += 1
            continue
        golden = GOLDEN_DIR / f"{name}.png"
        if args.update:
            GOLDEN_DIR.mkdir(parents=True, exist_ok=True)
            shutil.copy(shot, golden)
            print(f"updated {golden}")
            continue
        if not golden.exists():
            print(f"FAIL: missing golden {golden} (run with --update on lavapipe)")
            failures += 1
            continue
        aw, ah, actual = decode_png(shot.read_bytes())
        gw, gh, expected = decode_png(golden.read_bytes())
        if (aw, ah) != (gw, gh):
            print(f"FAIL: {name}: size {aw}x{ah} != golden {gw}x{gh}")
            failures += 1
            continue
        fraction = mismatch(actual, expected)
        print(f"{name}: mismatch {fraction:.6f} (limit {MAX_MISMATCH}, tolerance {TOLERANCE})")
        if fraction > MAX_MISMATCH:
            print(f"FAIL: {name}: capture differs; compare {shot} with {golden}")
            failures += 1
    if failures:
        return 1
    print("notes_app_lane: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())

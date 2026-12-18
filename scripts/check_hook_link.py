#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Engine link audit (issue #1559, docs/design/hook-cost-ledger.md section 4).

Inspects the defined symbols of two built probes with `nm`:

  hook_link_plain_probe   a generated component with no hook, linked against the scene engine only.
                          It must define no `tessera::ui::behavior::` symbol at all.
  hook_link_press_probe   a generated component calling `usePressFeedback`, linked against the
                          scene and behavior engines. It must define the press_feedback factory and
                          class, and no other behavior's factory, no `create_behavior` and no
                          `tessera::ui::behavior::registry`: generated code attaches through the
                          per-behavior factory, so the registry and the other behavior translation
                          units are not extracted from the static archive.

The manifest (src/compiler/analyzer/hooks-manifest.json) is the list of behaviors checked, so a new
behavior is covered without editing this script.

Usage:
    python -B scripts/check_hook_link.py --check --build-dir build/dev --nm /usr/bin/nm

Exit codes: 0 ok, 1 a violation, 2 usage error or a missing input.
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MANIFEST = ROOT / "src" / "compiler" / "analyzer" / "hooks-manifest.json"
PROBES = {
    "plain": ("tests/benchmarks/memory/hook_link_plain_probe",
              "tests/benchmarks/memory/Release/hook_link_plain_probe.exe"),
    "press": ("tests/benchmarks/memory/hook_link_press_probe",
              "tests/benchmarks/memory/Release/hook_link_press_probe.exe"),
}
EXPECTED = "press_feedback"


def behavior_names() -> list[str]:
    data = json.loads(MANIFEST.read_text(encoding="utf-8"))
    return sorted(
        hook["lowering"]["behavior"]
        for hook in data["hooks"]
        if hook.get("lowering", {}).get("kind") == "behavior"
    )


def find_probe(build_dir: Path, key: str) -> Path | None:
    for candidate in PROBES[key]:
        path = build_dir / candidate
        if path.exists():
            return path
    return None


def symbols(nm: str, binary: Path) -> tuple[list[str], str | None]:
    result = subprocess.run(
        [nm, "-C", "--defined-only", str(binary)],
        capture_output=True,
        text=True,
        check=False,
    )
    if result.returncode != 0:
        return [], f"nm failed on {binary.name} ({result.returncode}): {result.stderr.strip()}"
    lines = []
    for line in result.stdout.splitlines():
        # Keep only the symbol column: "<address> <type> <name>" or "<type> <name>".
        parts = line.split(None, 2 if line.split() and len(line.split()[0]) > 1 else 1)
        if parts:
            lines.append(parts[-1])
    return lines, None


def check_plain(lines: list[str]) -> list[str]:
    errors: list[str] = []
    if not any("tessera::ui::Node::" in line for line in lines):
        errors.append("plain probe: no scene symbol found; the symbol table looks stripped")
    leaked = [line for line in lines if "tessera::ui::behavior::" in line]
    if leaked:
        errors.append(
            "plain probe: a component with no hook links behavior symbols: " + leaked[0]
        )
    return errors


def check_press(lines: list[str], behaviors: list[str]) -> list[str]:
    errors: list[str] = []
    if not any("tessera::ui::Node::" in line for line in lines):
        errors.append("press probe: no scene symbol found; the symbol table looks stripped")
    if not any("tessera::ui::behavior::PressFeedback::" in line for line in lines):
        errors.append("press probe: the press_feedback behavior class is not defined")
    present_factories = [
        name
        for name in behaviors
        if any(f"create_{name}(" in line for line in lines)
    ]
    if present_factories != [EXPECTED]:
        errors.append(
            "press probe: expected exactly the press_feedback factory, found "
            + (", ".join(present_factories) if present_factories else "none")
        )
    if any("create_behavior(" in line for line in lines):
        errors.append("press probe: links create_behavior (the name registry), not the factory")
    if any("tessera::ui::behavior::registry(" in line for line in lines):
        errors.append("press probe: links tessera::ui::behavior::registry()")
    if any("Instance::attach(std::basic_string_view" in line for line in lines):
        errors.append("press probe: links the string-view attach overload")
    if any("Instance::attach_untargeted(std::basic_string_view" in line for line in lines):
        errors.append("press probe: links the string-view attach_untargeted overload")
    return errors


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--build-dir", default="build/dev")
    parser.add_argument("--nm", default="nm")
    args = parser.parse_args()
    if not args.check:
        parser.error("choose --check")
    if not MANIFEST.exists():
        print(f"missing {MANIFEST}", file=sys.stderr)
        return 2
    build_dir = Path(args.build_dir)
    errors: list[str] = []
    behaviors = behavior_names()
    for key in ("plain", "press"):
        probe = find_probe(build_dir, key)
        if probe is None:
            print(f"hook_link_{key}_probe is not built under {build_dir}", file=sys.stderr)
            return 2
        lines, error = symbols(args.nm, probe)
        if error:
            errors.append(error)
        elif key == "plain":
            errors += check_plain(lines)
        else:
            errors += check_press(lines, behaviors)
    for message in errors:
        print("hook-link:", message)
    if not errors:
        print("hook-link: ok")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())

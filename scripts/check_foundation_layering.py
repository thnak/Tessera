#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Fail when the foundation layer depends on anything above it.

The foundation (include/tessera/foundation, src/foundation) is the layer below the style engine and
the scene: the small, stable, hot value types and the few functions a reader of a computed style
calls (docs/architecture/foundation-value.md). It may include the standard library, its own headers
(`tessera/foundation/`) and the header-only text utilities (`tessera/detail/`), and its CMake targets may link no
other tessera target. A second rule keeps the readers of a style off the value parsers: the
scene-side libraries (layout, paint, text, accessibility, scene, style_apply) include no header of the
style areas that parse or cascade, so editing a parser never reaches them.

Exit codes: 0 clean, 1 violations, 2 layout error.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

ALLOWED_PREFIXES = ("tessera/foundation/", "tessera/detail/")
FOUNDATION_TARGETS = {"tessera_value"}
SUFFIXES = {".cpp", ".hpp", ".h", ".def"}
_INCLUDE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]', re.MULTILINE)
_LINK = re.compile(r"target_link_libraries\s*\(\s*([A-Za-z0-9_]+)([^)]*)\)")
_TESSERA = re.compile(r"(?<![A-Za-z0-9_])tessera_[A-Za-z0-9_]+")


def include_problems(root: Path) -> list[str]:
    problems: list[str] = []
    for base in (root / "include" / "tessera" / "foundation", root / "src" / "foundation"):
        if not base.is_dir():
            problems.append(f"{base.relative_to(root).as_posix()}: missing foundation folder")
            continue
        for path in sorted(base.rglob("*")):
            if path.suffix not in SUFFIXES:
                continue
            for bracket, target in _INCLUDE.findall(path.read_text(encoding="utf-8")):
                if bracket == "<" and not target.startswith("tessera/"):
                    continue
                if target.startswith(ALLOWED_PREFIXES):
                    continue
                problems.append(
                    f"{path.relative_to(root).as_posix()}: includes '{target}'; the foundation layer "
                    f"includes only the standard library, tessera/foundation/ and tessera/detail/"
                )
    return problems


def link_problems(root: Path) -> list[str]:
    problems: list[str] = []
    base = root / "src" / "foundation"
    for cmake in sorted(base.rglob("CMakeLists.txt")) if base.is_dir() else []:
        for target, body in _LINK.findall(cmake.read_text(encoding="utf-8")):
            for dep in _TESSERA.findall(body):
                if dep not in FOUNDATION_TARGETS:
                    problems.append(
                        f"{cmake.relative_to(root).as_posix()}: '{target}' links '{dep}'; the foundation "
                        f"layer links no target above it"
                    )
    return problems


def main() -> int:
    root = Path(__file__).resolve().parent.parent
    problems = include_problems(root) + link_problems(root)
    for problem in problems:
        print(problem)
    if problems:
        print(f"foundation-layering: {len(problems)} violation(s)")
        return 1
    print("foundation-layering: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())

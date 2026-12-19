#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Fail when a style area includes a header from an area above it.

The style engine (src/ui/style, include/tessera/ui/style) is one static library per area, listed
here bottom to top. An area may include only its own headers and the headers of areas before it in
AREAS, which is what keeps the area libraries free of link cycles (see
docs/architecture/style-areas.md). A new area, or a header that has to move to another area, is a
change to AREAS and to the area's CMakeLists.txt together.

Both the public form (`tessera/ui/style/<area>/x.hpp`) and the private form (`<area>/x.hpp`,
relative to src/ui/style) are checked. Exit codes: 0 clean, 1 violations, 2 layout error.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

AREAS = (
    "core",
    "color",
    "syntax",
    "query",
    "values",
    "text",
    "layout",
    "var",
    "selector",
    "computed",
    "properties",
    "stylesheet",
    "theme",
)

_INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.MULTILINE)
_SUFFIXES = {".cpp", ".hpp", ".h", ".def"}


def main() -> int:
    root = Path(__file__).resolve().parent.parent
    rank = {area: i for i, area in enumerate(AREAS)}
    roots = (root / "src" / "ui" / "style", root / "include" / "tessera" / "ui" / "style")
    problems: list[str] = []
    for base in roots:
        for entry in sorted(base.iterdir()):
            if entry.name in ("CMakeLists.txt", ".gitkeep"):
                continue
            if not entry.is_dir() or entry.name not in rank:
                problems.append(f"{entry.relative_to(root)}: not an area folder (AREAS in this script)")
        for path in sorted(base.rglob("*")):
            if path.suffix not in _SUFFIXES or path.parent == base:
                continue
            area = path.relative_to(base).parts[0]
            if area not in rank:
                continue
            for target in _INCLUDE.findall(path.read_text(encoding="utf-8")):
                parts = target.split("/")
                if target.startswith("tessera/ui/style/") and len(parts) >= 5:
                    other = parts[3]
                elif len(parts) == 2 and parts[0] in rank:
                    other = parts[0]
                else:
                    continue
                if other in rank and rank[other] > rank[area]:
                    problems.append(
                        f"{path.relative_to(root).as_posix()}: area '{area}' includes '{target}' "
                        f"from the higher area '{other}'"
                    )
    for problem in problems:
        print(problem)
    if problems:
        print(f"style-layering: {len(problems)} violation(s)")
        return 1
    print("style-layering: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())

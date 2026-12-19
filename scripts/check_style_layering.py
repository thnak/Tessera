#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Fail when a style area includes a header from an area above it.

The style engine (src/ui/style, include/tessera/ui/style) is one static library per area, listed
here bottom to top. An area may include only its own headers and the headers of areas before it in
AREAS, which is what keeps the area libraries free of link cycles (see
docs/architecture/style-areas.md). A new area, or a header that has to move to another area, is a
change to AREAS and to the area's CMakeLists.txt together.

Both the public form (`tessera/ui/style/<area>/x.hpp`) and the private form (`<area>/x.hpp`,
relative to src/ui/style) are checked. Two more rules keep the cascade out of the readers: the scene-side libraries (layout,
paint, text, accessibility, scene, style_apply) include and link no producing area, and the
animation runtime includes and links no `properties`, `stylesheet`, `theme` or `selector`.
Exit codes: 0 clean, 1 violations, 2 layout error.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

AREAS = (
    "color",
    "syntax",
    "query",
    "transform",
    "values",
    "text",
    "layout",
    "var",
    "selector",
    "computed",
    "assign",
    "properties",
    "stylesheet",
    "theme",
)

# The scene-side libraries read a computed style and never run the cascade or the value parsers, so
# they include no header of the producing areas (the cascade, the stylesheet, the themes, the text
# writers, the value grammars, colour parsing, the tokenizer parser and custom properties) and their own link lines name none of them (the `computed` area is the seam;
# docs/architecture/style-areas.md). Whatever has to ask a stylesheet for a style links the glue in
# `src/ui/scene_style`, above both.
CASCADE_FREE = ("layout", "paint", "text", "accessibility", "scene", "style_apply")
CASCADE_AREAS = ("properties", "stylesheet", "theme", "assign", "values", "color", "syntax", "var")

# The animation runtime may parse values (they build styles from
# declarations) but never run the cascade: no include of, and no link to, the areas that produce a
# computed style from a sheet. What has to cascade over a stylesheet lives in `src/ui/animation_style`
# (the view-transition pseudo-element resolver) or `src/ui/scene_style`, above both.
RUNTIME_NO_CASCADE = ("animation",)
RUNTIME_CASCADE_AREAS = ("properties", "stylesheet", "theme", "selector")

# (directories, banned areas, why, advice). A directory's own libraries are the targets named
# `tessera_<dir>` and `tessera_<dir>_*` in its CMakeLists.txt, not its tests.
RULES = (
    (
        CASCADE_FREE,
        CASCADE_AREAS,
        "layout, paint, text, accessibility and scene read a computed style and never run the cascade",
        "link tessera_style_computed and put the cascade call in src/ui/scene_style",
    ),
    (
        RUNTIME_NO_CASCADE,
        RUNTIME_CASCADE_AREAS,
        "the animation runtime never runs the cascade",
        "put the cascade call in src/ui/animation_style (tessera_animation_style)",
    ),
)


def _include_pattern(areas: tuple[str, ...]) -> re.Pattern[str]:
    return re.compile(
        r'^\s*#\s*include\s*[<"]tessera/ui/style/(' + "|".join(areas) + r")/", re.MULTILINE
    )


def _link_pattern(areas: tuple[str, ...]) -> re.Pattern[str]:
    return re.compile(
        r"(?<![A-Za-z0-9_])tessera_style(?:_(?:" + "|".join(areas) + r"))?(?![A-Za-z0-9_])"
    )


_LINK_COMMAND = re.compile(r"target_link_libraries\s*\(\s*([A-Za-z0-9_]+)")

_INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.MULTILINE)
_SUFFIXES = {".cpp", ".hpp", ".h", ".def"}


def _command_body(text: str, start: int) -> str:
    depth = 1
    i = start
    while i < len(text) and depth:
        depth += {"(": 1, ")": -1}.get(text[i], 0)
        i += 1
    return text[start : i - 1]


def cascade_free_problems(root: Path) -> list[str]:
    """Includes and link lines that tie the cascade-free libraries to the cascade."""
    problems: list[str] = []
    for names, areas, why, advice in RULES:
        include_re = _include_pattern(areas)
        link_re = _link_pattern(areas)
        for name in names:
            own = f"tessera_{name}"
            for base in (root / "src" / "ui" / name, root / "include" / "tessera" / "ui" / name):
                if not base.is_dir():
                    continue
                for path in sorted(base.rglob("*")):
                    if path.suffix in _SUFFIXES:
                        for match in include_re.finditer(path.read_text(encoding="utf-8")):
                            problems.append(
                                f"{path.relative_to(root).as_posix()}: includes a "
                                f"'{match.group(1)}' header; {why}"
                            )
            cmake = root / "src" / "ui" / name / "CMakeLists.txt"
            if not cmake.is_file():
                continue
            text = cmake.read_text(encoding="utf-8")
            for command in _LINK_COMMAND.finditer(text):
                target = command.group(1)
                if target != own and not target.startswith(own + "_"):
                    continue
                body = _command_body(text, command.end())
                for link in link_re.finditer(body):
                    problems.append(
                        f"{cmake.relative_to(root).as_posix()}: '{target}' links "
                        f"'{link.group(0)}'; {advice}"
                    )
    return problems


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
    problems.extend(cascade_free_problems(root))
    for problem in problems:
        print(problem)
    if problems:
        print(f"style-layering: {len(problems)} violation(s)")
        return 1
    print("style-layering: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
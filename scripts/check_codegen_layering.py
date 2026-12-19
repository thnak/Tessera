#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Fail when a codegen area includes or links an area above it.

The C++ code generator (src/compiler/codegen) is one static library per area, listed here bottom to
top. An area may include only its own headers and the headers of areas before it in AREAS, and its
CMake target may link only tessera_ir and the area libraries before it. That keeps the area
libraries free of link cycles and is what lets an edit rebuild its own area and the areas above it
instead of the whole generator (docs/architecture/codegen-areas.md). A new area, or a header that
has to move to another area, is a change to AREAS and to the area's CMakeLists.txt together.

Three further rules keep the generator IR-only: the public header include/tessera/compiler/codegen
names no private area header, no area links the tessera_codegen umbrella, and the foreach in the
module CMakeLists.txt lists exactly AREAS, in order.

The private form of an include is "<area>/x.hpp", relative to src/compiler/codegen/src. A bare
"x.hpp" is a header of the including file's own folder.
Exit codes: 0 clean, 1 violations, 2 layout error.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

AREAS = (
    "core",
    "expr",
    "reads",
    "plan",
    "events",
    "elements",
    "hooks",
    "forms",
    "media",
    "props",
    "nodes",
    "children",
    "component",
    "module",
)

LIB_PREFIX = "tessera_codegen_"
SUFFIXES = {".cpp", ".hpp", ".h"}
_INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.MULTILINE)
_LINK = re.compile(r"target_link_libraries\s*\(\s*([A-Za-z0-9_]+)([^)]*)\)")
_TESSERA = re.compile(r"(?<![A-Za-z0-9_])tessera_[A-Za-z0-9_]+")
_FOREACH = re.compile(r"foreach\s*\(\s*area\s+IN\s+ITEMS\s+([^)]*)\)")


def module_dir(root: Path) -> Path:
    return root / "src" / "compiler" / "codegen"


def include_problems(root: Path) -> list[str]:
    """Includes that point from an area to a higher area, and files outside an area folder."""
    problems: list[str] = []
    rank = {area: i for i, area in enumerate(AREAS)}
    base = module_dir(root) / "src"
    if not base.is_dir():
        return [f"{base.relative_to(root).as_posix()}: missing codegen source folder"]
    for entry in sorted(base.iterdir()):
        if entry.is_dir():
            if entry.name not in rank:
                problems.append(
                    f"{entry.relative_to(root).as_posix()}: not an area folder (AREAS in this script)"
                )
        elif entry.suffix in SUFFIXES:
            problems.append(
                f"{entry.relative_to(root).as_posix()}: a source file outside an area folder"
            )
    for path in sorted(base.rglob("*")):
        if path.suffix not in SUFFIXES or path.parent == base:
            continue
        area = path.relative_to(base).parts[0]
        if area not in rank:
            continue
        for target in _INCLUDE.findall(path.read_text(encoding="utf-8")):
            parts = target.split("/")
            if len(parts) == 2 and parts[0] in rank and rank[parts[0]] > rank[area]:
                problems.append(
                    f"{path.relative_to(root).as_posix()}: area '{area}' includes '{target}' "
                    f"from the higher area '{parts[0]}'"
                )
    public = module_dir(root) / "include"
    if public.is_dir():
        for path in sorted(public.rglob("*")):
            if path.suffix not in SUFFIXES:
                continue
            for target in _INCLUDE.findall(path.read_text(encoding="utf-8")):
                parts = target.split("/")
                if len(parts) == 2 and parts[0] in rank:
                    problems.append(
                        f"{path.relative_to(root).as_posix()}: the public header includes the private "
                        f"area header '{target}'"
                    )
    return problems


def link_problems(root: Path) -> list[str]:
    """Link lines that name a higher area, the umbrella, or a library outside the generator."""
    problems: list[str] = []
    rank = {area: i for i, area in enumerate(AREAS)}
    base = module_dir(root) / "src"
    for area in AREAS:
        cmake = base / area / "CMakeLists.txt"
        if not cmake.is_file():
            problems.append(f"{cmake.relative_to(root).as_posix()}: missing area CMakeLists.txt")
            continue
        text = cmake.read_text(encoding="utf-8")
        if f"add_library({LIB_PREFIX}{area} " not in text:
            problems.append(
                f"{cmake.relative_to(root).as_posix()}: does not define {LIB_PREFIX}{area}"
            )
        own = LIB_PREFIX + area
        for target, body in _LINK.findall(text):
            if target != own:
                continue
            for dep in _TESSERA.findall(body):
                if dep == "tessera_ir":
                    continue
                name = dep[len(LIB_PREFIX) :] if dep.startswith(LIB_PREFIX) else None
                if name in rank:
                    if rank[name] > rank[area]:
                        problems.append(
                            f"{cmake.relative_to(root).as_posix()}: '{own}' links '{dep}', "
                            f"the higher area '{name}'"
                        )
                elif dep == "tessera_codegen":
                    problems.append(
                        f"{cmake.relative_to(root).as_posix()}: '{own}' links the tessera_codegen "
                        f"umbrella; link the area libraries beneath it"
                    )
                else:
                    problems.append(
                        f"{cmake.relative_to(root).as_posix()}: '{own}' links '{dep}'; the code "
                        f"generator reads the IR only (tessera_ir)"
                    )
    return problems


def registration_problems(root: Path) -> list[str]:
    """The module CMakeLists.txt adds exactly the areas of AREAS, in order."""
    cmake = module_dir(root) / "CMakeLists.txt"
    if not cmake.is_file():
        return [f"{cmake.relative_to(root).as_posix()}: missing"]
    match = _FOREACH.search(cmake.read_text(encoding="utf-8"))
    if match is None:
        return [f"{cmake.relative_to(root).as_posix()}: no 'foreach (area IN ITEMS ...)' of the areas"]
    listed = tuple(match.group(1).split())
    if listed != AREAS:
        return [
            f"{cmake.relative_to(root).as_posix()}: the area foreach lists {' '.join(listed)}; "
            f"AREAS is {' '.join(AREAS)}"
        ]
    return []


def problems_of(root: Path) -> list[str]:
    return include_problems(root) + link_problems(root) + registration_problems(root)


def main() -> int:
    root = Path(__file__).resolve().parent.parent
    if not module_dir(root).is_dir():
        print("codegen-layering: src/compiler/codegen is missing")
        return 2
    problems = problems_of(root)
    for problem in problems:
        print(problem)
    if problems:
        print(f"codegen-layering: {len(problems)} violation(s)")
        return 1
    print("codegen-layering: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())

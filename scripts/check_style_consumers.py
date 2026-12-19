#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Fail when a CMake target outside the allowlist links the `tessera_style` umbrella.

The style engine is one static library per area (docs/architecture/style-areas.md).
`tessera_style` is an INTERFACE umbrella over all of them, so a target that links it relinks on an
edit to any area. A target links the areas it uses (`tessera_style_<area>`) instead; the gate keeps
that narrowing in place. Targets that cannot be narrowed from a native build (the Wasm lane, which
the Linux nm analysis does not cover) are listed in scripts/style_consumers_allow.txt, one target
(or list variable) per line, `#` starts a comment.

The CMake files are scanned as text: each non-comment `tessera_style` token is attributed to the
first argument of its enclosing command (`target_link_libraries(<target> ...)`,
`tessera_add_test_executable(<target> ... LIBS ...)`, `set(<list> ...)`). Exit codes: 0 clean,
1 violations.
"""

from __future__ import annotations

import argparse
import os
import re
import sys
from pathlib import Path

UMBRELLA = re.compile(r"(?<![A-Za-z0-9_])tessera_style(?![A-Za-z0-9_])")
ALLOW_NAME = "style_consumers_allow.txt"
SKIP_DIRS = {".git", ".claude", "build", "out", "third_party", "_deps", "node_modules"}


def enclosing_command(text: str, pos: int) -> tuple[str, str | None]:
    depth = 0
    i = pos
    while i > 0:
        i -= 1
        c = text[i]
        if c == ")":
            depth += 1
        elif c == "(":
            if depth == 0:
                break
            depth -= 1
    j = i - 1
    while j >= 0 and (text[j].isalnum() or text[j] == "_"):
        j -= 1
    first = re.match(r"\s*([^\s)]+)", text[i + 1 :])
    return text[j + 1 : i], (first.group(1) if first else None)


def cmake_files(root: Path):
    for base, dirs, names in os.walk(root):
        dirs[:] = sorted(d for d in dirs if d not in SKIP_DIRS)
        for name in sorted(names):
            if name == "CMakeLists.txt" or name.endswith(".cmake"):
                yield Path(base) / name


def load_allow(path: Path) -> set[str]:
    if not path.exists():
        return set()
    names = set()
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.split("#", 1)[0].strip()
        if line:
            names.add(line)
    return names


def find_consumers(root: Path) -> list[tuple[str, int, str]]:
    found = []
    for path in cmake_files(root):
        text = path.read_text(encoding="utf-8")
        for m in UMBRELLA.finditer(text):
            line_start = text.rfind("\n", 0, m.start()) + 1
            if text[line_start : m.start()].lstrip().startswith("#"):
                continue
            command, name = enclosing_command(text, m.start())
            if name == "tessera_style":  # the umbrella's own definition
                continue
            line = text.count("\n", 0, m.start()) + 1
            found.append((path.relative_to(root).as_posix(), line, name or command))
    return found


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parent.parent)
    args = parser.parse_args(argv)
    root = args.root.resolve()
    allow = load_allow(root / "scripts" / ALLOW_NAME)
    problems = [
        f"{rel}:{line}: '{name}' links the tessera_style umbrella; link the tessera_style_<area> "
        f"libraries it uses (docs/architecture/style-areas.md)"
        for rel, line, name in find_consumers(root)
        if name not in allow
    ]
    for problem in problems:
        print(problem)
    if problems:
        print(f"style-consumers: {len(problems)} violation(s)")
        return 1
    print("style-consumers: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())

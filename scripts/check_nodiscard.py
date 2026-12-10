#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""[[nodiscard]] gate for fallible public APIs (ADR-127, "Check every return value").

A function that returns `std::expected` reports failure through its return value, so dropping the
value drops the error. The compiler can only say so when the declaration is `[[nodiscard]]`;
`-Werror` then turns the unused-result warning into a build failure. This gate reads the public
headers (`include/`) and fails when a declaration that returns `std::expected<...>` is not marked,
so a new public API cannot go in with a silently ignorable error.

It is a line scanner, not a parser, on purpose: it needs no compiler or build tree, like
`check_enum_size.py`. A declaration counts when its line starts (after specifiers such as
`static`, `virtual`, `inline`, `constexpr`, `friend`) with `std::expected<` and contains a `(`.
The attribute may sit on that line or on the line before it. `await_resume` is exempt: its result is
the value of a `co_await` expression, which the language already forces the caller to consume.

Usage:
  python -B scripts/check_nodiscard.py
"""

from __future__ import annotations

import re
import sys
from pathlib import Path
from typing import List, Optional, Sequence

SCRIPTS_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPTS_DIR.parent

SCAN_ROOTS = ("include",)
SUFFIXES = (".hpp", ".h")

DECL_RE = re.compile(
    r"^\s*(?:\[\[[^\]]*\]\]\s*)*(?:(?:static|inline|virtual|constexpr|friend)\s+)*std::expected<.*\("
)
SKIP_RE = re.compile(r"^\s*(?:using|return|//)|=\s*std::expected")
EXEMPT_NAMES = ("await_resume",)


def violations(path: Path) -> List[int]:
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    found: List[int] = []
    for index, line in enumerate(lines):
        if not DECL_RE.match(line) or SKIP_RE.match(line):
            continue
        if any(name in line for name in EXEMPT_NAMES):
            continue
        if "nodiscard" in line or (index > 0 and "nodiscard" in lines[index - 1]):
            continue
        found.append(index + 1)
    return found


def main(argv: Optional[Sequence[str]] = None) -> int:
    root = REPO_ROOT
    bad: List[str] = []
    checked = 0
    for name in SCAN_ROOTS:
        base = root / name
        if not base.is_dir():
            continue
        for path in sorted(base.rglob("*")):
            if path.is_file() and path.suffix in SUFFIXES:
                checked += 1
                for line in violations(path):
                    bad.append("{}:{}".format(path.relative_to(root).as_posix(), line))
    if bad:
        for entry in bad:
            print("error: {}: a function returning std::expected must be [[nodiscard]]".format(entry))
        print("nodiscard: {} unmarked declaration(s) in {} header(s)".format(len(bad), checked))
        return 1
    print("nodiscard: every std::expected-returning declaration in {} public header(s) is marked".format(checked))
    return 0


if __name__ == "__main__":
    sys.exit(main())

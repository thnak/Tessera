#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Header self-containment check: every public header must compile on its own, with no PCH.

A precompiled std-header set (TESSERA_PRECOMPILE_STD_HEADERS, docs/design/build-time-analysis.md)
makes every translation unit see <string>, <vector>, <memory> and friends before its own includes, so
a header that forgot one compiles in the PCH build and breaks in a build without it. This script is the
guard: it compiles one tiny translation unit per header under include/ that does nothing but
`#include` that header, with `-fsyntax-only` and no PCH, and fails if any does not compile.

Headers that need an optional dependency are skipped by listing them in
scripts/header_self_containment_skip.txt (one repository-relative path per line, # comments).

Usage:
  python -B scripts/check_header_self_contained.py [--cxx c++] [--jobs N] [--root include] [PATH ...]

PATH arguments (repository-relative headers) restrict the run, e.g. to the headers a change touched.
Exit codes: 0 all headers compile, 1 at least one does not, 2 setup failure.
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from typing import List, Optional, Sequence, Tuple

REPO_ROOT = Path(__file__).resolve().parent.parent
SKIP_FILE = Path(__file__).resolve().parent / "header_self_containment_skip.txt"
HEADER_SUFFIXES = (".hpp", ".h")


def load_skips(path: Path) -> set:
    if not path.is_file():
        return set()
    skips = set()
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.split("#", 1)[0].strip()
        if line:
            skips.add(line)
    return skips


def list_headers(root: Path, only: Sequence[str]) -> List[str]:
    if only:
        return sorted(p.replace("\\", "/") for p in only if p.endswith(HEADER_SUFFIXES))
    found = []
    for path in sorted(root.rglob("*")):
        if path.suffix in HEADER_SUFFIXES and path.is_file():
            found.append(path.relative_to(REPO_ROOT).as_posix())
    return found


def compile_command(cxx: str, header: str, work: Path) -> Tuple[List[str], Path]:
    """The compile of one header, plus the TU written for it."""
    tu = work / (header.replace("/", "__") + ".cpp")
    tu.write_text('#include "%s"\n' % (REPO_ROOT / header).as_posix(), encoding="utf-8")
    name = Path(cxx).name.lower()
    if name in ("cl", "cl.exe", "clang-cl", "clang-cl.exe"):
        args = [cxx, "/nologo", "/std:c++latest", "/utf-8", "/permissive-", "/Zs", "/EHsc", "/W4",
                "/I", str(REPO_ROOT / "include"), "/Tp", str(tu)]
    else:
        args = [cxx, "-std=c++23", "-fsyntax-only", "-Wall", "-Wextra", "-Wpedantic",
                "-I", str(REPO_ROOT / "include"), "-x", "c++", str(tu)]
    return args, tu


def check_one(cxx: str, header: str, work: Path) -> Tuple[str, Optional[str]]:
    args, _ = compile_command(cxx, header, work)
    proc = subprocess.run(args, capture_output=True, text=True, errors="replace", cwd=REPO_ROOT)
    if proc.returncode == 0:
        return header, None
    return header, (proc.stdout + proc.stderr).strip()


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--cxx", default=os.environ.get("CXX") or shutil.which("c++") or "c++")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 2)
    parser.add_argument("--root", default="include")
    parser.add_argument("paths", nargs="*")
    args = parser.parse_args(argv)

    if not shutil.which(args.cxx):
        print("error: compiler not found: %s" % args.cxx, file=sys.stderr)
        return 2
    skips = load_skips(SKIP_FILE)
    headers = [h for h in list_headers(REPO_ROOT / args.root, args.paths) if h not in skips]
    if not headers:
        print("no headers to check")
        return 0

    failures = []
    with tempfile.TemporaryDirectory(prefix="tessera-hdr-") as tmp:
        work = Path(tmp)
        with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
            for header, error in pool.map(lambda h: check_one(args.cxx, h, work), headers):
                if error is not None:
                    failures.append((header, error))
    for header, error in failures:
        print("FAIL %s\n%s\n" % (header, "\n".join(error.splitlines()[:12])))
    print("%d headers checked, %d not self-contained" % (len(headers), len(failures)))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())

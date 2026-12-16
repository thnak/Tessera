#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Fail when one first-party source file is compiled by more than one CMake target.

Why: a test that lists another library's sources instead of linking it compiles the same
translation unit again. On 2026-12-15 that was about 60% of a full MSVC Release build's compile
CPU (scene preview sources ~42 times, gallery pages 15 times); see
docs/design/build-time-analysis.md, section "Duplicate compilation". The fix is always the same:
compile the sources once in a library (STATIC or OBJECT) and link it.

Input is the build tree's compile_commands.json (CMAKE_EXPORT_COMPILE_COMMANDS=ON; Ninja and
Makefile generators). The target of an entry is read from its object path
(`CMakeFiles/<target>.dir/...`), for GCC/Clang (`-o`) and MSVC (`/Fo`, `-Fo`) command lines.

Exceptions live in scripts/duplicate_sources_allow.txt: one `<glob>  # reason` per line, globs
relative to the source root (generated files: relative to the build root, prefixed `<build>/`).
An entry without a reason is an error.

Exit codes: 0 no unexpected duplicate, 1 duplicates found, 2 usage or input error.
"""

from __future__ import annotations

import argparse
import fnmatch
import json
import re
import shlex
import sys
from collections import defaultdict
from pathlib import Path, PurePosixPath

_TARGET_RE = re.compile(r"CMakeFiles/([^/]+)\.dir/")


def _norm(path: str) -> str:
    return str(PurePosixPath(path.replace("\\", "/")))


def _object_path(entry: dict) -> str | None:
    if "output" in entry:
        return entry["output"]
    args = entry.get("arguments")
    if args is None:
        command = entry.get("command", "")
        try:
            args = shlex.split(command, posix=not command.lstrip().startswith(("cl", '"cl')))
        except ValueError:
            args = command.split()
    for i, arg in enumerate(args):
        if arg == "-o" and i + 1 < len(args):
            return args[i + 1]
        for prefix in ("/Fo", "-Fo"):
            if arg.startswith(prefix) and len(arg) > len(prefix):
                return arg[len(prefix):]
    return None


def _relative(path: str, source_root: str, build_root: str) -> str | None:
    """Repo-relative path, `<build>/...` for generated files, None for third-party."""
    if path.startswith(build_root + "/"):
        rel = path[len(build_root) + 1:]
        if rel.startswith("_deps/"):
            return None
        return "<build>/" + rel
    if path.startswith(source_root + "/"):
        rel = path[len(source_root) + 1:]
        if rel.startswith("third_party/"):
            return None
        return rel
    return None


def _load_allow(path: Path) -> list[tuple[str, str]]:
    allow: list[tuple[str, str]] = []
    if not path.exists():
        return allow
    for lineno, raw in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        pattern, _, reason = line.partition("#")
        if not reason.strip():
            raise ValueError(f"{path}:{lineno}: an exception needs a reason after '#'")
        allow.append((pattern.strip(), reason.strip()))
    return allow


def find_duplicates(entries: list[dict], source_root: str, build_root: str) -> dict[str, set[str]]:
    targets: dict[str, set[str]] = defaultdict(set)
    for entry in entries:
        directory = _norm(entry.get("directory", ""))
        source = _norm(entry["file"])
        if not source.startswith("/") and not re.match(r"^[A-Za-z]:/", source):
            source = _norm(f"{directory}/{source}")
        rel = _relative(source, source_root, build_root)
        if rel is None:
            continue
        obj = _object_path(entry)
        if obj is None:
            continue
        match = _TARGET_RE.search(_norm(obj))
        if match:
            targets[rel].add(match.group(1))
    return {src: tgts for src, tgts in targets.items() if len(tgts) > 1}


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("build_dir", type=Path, help="build tree with compile_commands.json")
    parser.add_argument("--source-dir", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--allow", type=Path,
                        default=Path(__file__).resolve().parent / "duplicate_sources_allow.txt")
    parser.add_argument("--report", action="store_true",
                        help="list every duplicate, allowed ones included, and exit 0")
    args = parser.parse_args(argv)

    database = args.build_dir / "compile_commands.json"
    if not database.exists():
        print(f"error: {database} not found (configure with CMAKE_EXPORT_COMPILE_COMMANDS=ON)",
              file=sys.stderr)
        return 2
    try:
        allow = _load_allow(args.allow)
    except ValueError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2

    entries = json.loads(database.read_text(encoding="utf-8"))
    duplicates = find_duplicates(entries, _norm(str(args.source_dir.resolve())),
                                 _norm(str(args.build_dir.resolve())))

    unexpected = {}
    for src, tgts in sorted(duplicates.items()):
        if not any(fnmatch.fnmatchcase(src, pattern) for pattern, _ in allow):
            unexpected[src] = tgts

    shown = duplicates if args.report else unexpected
    extra = sum(len(t) - 1 for t in shown.values())
    for src, tgts in sorted(shown.items(), key=lambda kv: (-len(kv[1]), kv[0])):
        print(f"{len(tgts):4d}x {src}: {', '.join(sorted(tgts))}")
    print(f"duplicate sources: {len(duplicates)} ({len(duplicates) - len(unexpected)} allowed); "
          f"redundant compiles listed: {extra}")
    if args.report or not unexpected:
        return 0
    print("Compile each of these once in a library and link it, or add a reasoned exception to "
          f"{args.allow.name}.", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())

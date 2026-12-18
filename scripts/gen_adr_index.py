#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Generate and verify the ADR index table and dependency graph in decisions/README.md.

The generated blocks sit between the HTML comment markers rendered by ``adr_metadata.py``:
the index table lists every ADR with its title, fixed-set status and area; the graph lists each
ADR's supersede/amend relations and the ADR links from its Related metadata. The rest of
decision ``README.md`` (status legend, rules, adding an ADR) is hand-written and left untouched.

Usage (stdlib only, deterministic, runs from any directory):

    python -B scripts/gen_adr_index.py --write
    python -B scripts/gen_adr_index.py --check

Exit codes: 0 pass, 1 stale/missing block or metadata parse failure, 2 usage/unreadable input.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path
from typing import List, Optional, Sequence

SCRIPT_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPT_DIR.parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

import adr_metadata as adr  # noqa: E402  (sibling script, stdlib only)


def readme_path(repo_root: Path) -> Path:
    return repo_root / "decisions" / "README.md"


def check(repo_root: Path) -> List[str]:
    problems: List[str] = []
    metas = adr.load_adrs(repo_root)
    for meta in metas:
        for issue in meta.errors:
            problems.append("{}:{} {}".format(issue.file, issue.line, issue.message))
    path = readme_path(repo_root)
    if not path.is_file():
        problems.append("decisions/README.md is missing")
        return problems
    text = path.read_text(encoding="utf-8")
    try:
        expected = adr.apply_generated_blocks(text, metas)
    except ValueError as error:
        problems.append("decisions/README.md: {}".format(error))
        return problems
    if expected != text:
        problems.append(
            "decisions/README.md is stale: run python3 -B scripts/gen_adr_index.py --write"
        )
    return problems


def write(repo_root: Path) -> int:
    metas = adr.load_adrs(repo_root)
    problems = [
        "{}:{} {}".format(issue.file, issue.line, issue.message)
        for meta in metas
        for issue in meta.errors
    ]
    if problems:
        for problem in problems:
            print("ERROR {}".format(problem), file=sys.stderr)
        return 1
    path = readme_path(repo_root)
    if not path.is_file():
        print("ERROR decisions/README.md is missing", file=sys.stderr)
        return 1
    text = path.read_text(encoding="utf-8")
    try:
        updated = adr.apply_generated_blocks(text, metas)
    except ValueError as error:
        print("ERROR decisions/README.md: {}".format(error), file=sys.stderr)
        return 1
    if updated != text:
        path.write_text(updated, encoding="utf-8")
    print("adr index written: {} ADR(s)".format(len(metas)))
    return 0


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--repo-root", default=str(REPO_ROOT))
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--write", action="store_true", help="rewrite the generated blocks in decisions/README.md")
    mode.add_argument("--check", action="store_true", help="verify the generated blocks are current")
    args = parser.parse_args(argv)

    repo_root = Path(args.repo_root).resolve()
    if not (repo_root / "decisions").is_dir():
        print("error: no decisions directory under {}".format(repo_root), file=sys.stderr)
        return 2
    if args.write:
        return write(repo_root)
    problems = check(repo_root)
    for problem in problems:
        print("ERROR {}".format(problem))
    if problems:
        print("adr index: {} problem(s)".format(len(problems)))
        return 1
    print("adr index: decisions/README.md matches {} ADR(s)".format(len(adr.load_adrs(repo_root))))
    return 0


if __name__ == "__main__":
    sys.exit(main())

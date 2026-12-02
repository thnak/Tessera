#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Supply-chain gate: every remote GitHub Action must be pinned to a full commit SHA.

A tag such as ``@v4`` is mutable: the action's owner can move it to new code at any time, so a
workflow that says ``actions/checkout@v4`` runs whatever the tag points at on the day of the run.
This gate requires ``uses: owner/repo@<40-hex commit>`` and allows a trailing ``# v4.1.1`` comment
so the human-readable version is still visible. Local actions (``uses: ./.github/actions/x``) are
not remote and are not pinned.

Scans ``.github/workflows/*.yml`` and ``.github/actions/*/action.yml``. Docker and composite local
steps are not affected; a Docker *image* reference (``docker://...``) has no commit SHA and is
reported as a finding so it cannot slip in unnoticed.

Stdlib only, deterministic sorted output; exit 1 on any finding, 0 when every remote action is
pinned, 2 usage error (no workflow directory).

Usage:
  python -B scripts/check_action_pins.py [--repo-root PATH] [--json]
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import List, Optional, Sequence

SCRIPTS_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPTS_DIR.parent

# `uses:` anywhere in a workflow step. The value ends at whitespace or a trailing comment.
USES_RE = re.compile(r"^\s*(?:-\s*)?uses:\s*(?P<value>[^\s#]+)")
PINNED_RE = re.compile(r"^(?P<action>[^@\s]+)@(?P<sha>[0-9a-f]{40})$")
VERSION_COMMENT_RE = re.compile(r"#\s*(?P<version>\S+)")


@dataclass(frozen=True)
class Finding:
    file: str
    line: int
    value: str
    reason: str


def workflow_files(repo_root: Path) -> List[Path]:
    found: List[Path] = []
    found.extend(sorted((repo_root / ".github" / "workflows").glob("*.yml")))
    found.extend(sorted((repo_root / ".github" / "workflows").glob("*.yaml")))
    actions_dir = repo_root / ".github" / "actions"
    if actions_dir.is_dir():
        found.extend(sorted(actions_dir.glob("*/action.yml")))
        found.extend(sorted(actions_dir.glob("*/action.yaml")))
    return found


def scan_file(path: Path, repo_root: Path) -> List[Finding]:
    findings: List[Finding] = []
    rel = path.relative_to(repo_root).as_posix()
    for number, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
        match = USES_RE.match(line)
        if not match:
            continue
        value = match.group("value").rstrip(",")
        if value.startswith("./"):
            continue  # a local action in this repository, not fetched from a remote
        if value.startswith("docker://"):
            findings.append(
                Finding(rel, number, value, "container image actions are not SHA-pinned actions")
            )
            continue
        if PINNED_RE.match(value):
            continue
        if "@" not in value:
            findings.append(Finding(rel, number, value, "remote action has no @<ref>"))
            continue
        action, ref = value.rsplit("@", 1)
        findings.append(
            Finding(
                rel,
                number,
                value,
                "{} is pinned to '{}' (mutable); use the full 40-hex commit SHA".format(
                    action, ref
                ),
            )
        )
    return findings


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--repo-root", default=str(REPO_ROOT))
    parser.add_argument("--json", action="store_true", dest="as_json")
    args = parser.parse_args(argv)

    repo_root = Path(args.repo_root).resolve()
    if not (repo_root / ".github" / "workflows").is_dir():
        print("error: no .github/workflows directory under {}".format(repo_root), file=sys.stderr)
        return 2

    findings: List[Finding] = []
    files = workflow_files(repo_root)
    for path in files:
        findings.extend(scan_file(path, repo_root))

    if args.as_json:
        payload = {
            "ok": not findings,
            "gate": "action-pins",
            "files": [path.relative_to(repo_root).as_posix() for path in files],
            "findings": [
                {"file": f.file, "line": f.line, "value": f.value, "reason": f.reason}
                for f in findings
            ],
            "exit_code": 1 if findings else 0,
        }
        print(json.dumps(payload, indent=2, sort_keys=True))
    elif findings:
        print("error: third-party GitHub Actions must be pinned to a full commit SHA:")
        for finding in findings:
            print("  {}:{}: {}  ({})".format(finding.file, finding.line, finding.value, finding.reason))
        print(
            "Resolve a tag with `gh api repos/<owner>/<repo>/git/ref/tags/<tag>` (follow "
            "object.url for an annotated tag) and append `# <tag>` after the SHA."
        )
    else:
        print(
            "action-pins: {} workflow/action file(s), every remote action is SHA-pinned".format(
                len(files)
            )
        )

    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main())

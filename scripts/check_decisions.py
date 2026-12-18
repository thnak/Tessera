#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Architecture Decision Record metadata and consistency gate (issue #1856).

Checks ``decisions/ADR-*`` without network access and without writing anything:

* every ADR has the metadata block under its ``# ADR-NNN: Title`` heading (fixed-set Status,
  ISO Date, Area, Issues, and optional Supersedes / Superseded-by / Amends);
* the heading id matches the file or folder id, ids are unique, and every metadata list is valid;
* relation targets exist and are not self-references;
* supersede links are two-sided: ``ADR-A`` that ``Supersedes: ADR-B`` requires ``ADR-B`` to list
  ``Superseded-by: ADR-A`` and have status ``Superseded`` (and vice versa), so status/text
  mismatches and one-sided links are errors;
* the supersede/amend precedence graph has no cycles;
* the generated index table and dependency graph in ``decisions/README.md`` match the metadata.

Output is deterministic and sorted: ``ERROR file:line message`` / ``WARN file:line message``.
Exit codes: 0 = no errors (warnings are fine), 1 = at least one error, 2 = usage error.

Run from any directory: ``python -B scripts/check_decisions.py [--json] [--repo-root PATH]``.
After changing ADR metadata, regenerate the README blocks with
``python -B scripts/gen_adr_index.py --write``.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Set, Tuple

SCRIPT_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPT_DIR.parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

import adr_metadata as adr  # noqa: E402  (sibling script, stdlib only)
import gen_adr_index  # noqa: E402  (sibling script, stdlib only)


@dataclass(frozen=True, order=True)
class Finding:
    file: str
    line: int
    severity: str  # "ERROR" | "WARN"
    message: str


def _find_cycles(metas: Sequence[adr.AdrMetadata]) -> List[List[str]]:
    edges: Dict[str, Set[str]] = {}
    for meta in metas:
        targets = set(meta.supersedes) | set(meta.amends)
        edges[meta.adr_id] = {target for target in targets if target != meta.adr_id}
    state: Dict[str, int] = {}  # 0 unseen, 1 visiting, 2 done
    stack: List[str] = []
    cycles: List[List[str]] = []
    seen_cycles: Set[Tuple[str, ...]] = set()

    def visit(node: str) -> None:
        state[node] = 1
        stack.append(node)
        for target in sorted(edges.get(node, ()), key=lambda item: int(item[4:])):
            if target not in edges:
                continue
            if state.get(target, 0) == 0:
                visit(target)
            elif state.get(target) == 1:
                start = stack.index(target)
                cycle = tuple(stack[start:] + [target])
                canonical = min(
                    cycle[:-1][offset:] + cycle[:-1][:offset] + (cycle[-1],)
                    for offset in range(len(cycle) - 1)
                )
                if canonical not in seen_cycles:
                    seen_cycles.add(canonical)
                    cycles.append(list(canonical))
        stack.pop()
        state[node] = 2

    for meta in sorted(metas, key=lambda item: item.number):
        if state.get(meta.adr_id, 0) == 0:
            visit(meta.adr_id)
    return sorted(cycles)


def collect_findings(repo_root: Path) -> Tuple[List[Finding], int]:
    metas = adr.load_adrs(repo_root)
    by_id: Dict[str, adr.AdrMetadata] = {meta.adr_id: meta for meta in metas}
    findings: List[Finding] = []
    for meta in metas:
        for issue in meta.errors:
            findings.append(Finding(issue.file, issue.line, "ERROR", issue.message))

    for meta in metas:
        rel = meta.rel_path
        for target in meta.supersedes:
            if target not in by_id:
                findings.append(Finding(rel, meta.lines.get("supersedes", 1), "ERROR",
                                        "Supersedes target {} does not exist".format(target)))
                continue
            other = by_id[target]
            if meta.adr_id not in other.superseded_by:
                findings.append(
                    Finding(rel, meta.lines.get("supersedes", 1), "ERROR",
                            "one-sided supersede link: {} Supersedes {} but {} has no "
                            "Superseded-by: {}".format(meta.adr_id, target, target, meta.adr_id))
                )
            if other.status != "Superseded":
                findings.append(
                    Finding(other.rel_path, other.lines.get("status", 1), "ERROR",
                            "status/text mismatch: {} is superseded by {} but its Status is {} "
                            "(expected Superseded)".format(target, meta.adr_id, other.status or "missing"))
                )
        for target in meta.superseded_by:
            if target not in by_id:
                findings.append(Finding(rel, meta.lines.get("superseded_by", 1), "ERROR",
                                        "Superseded-by target {} does not exist".format(target)))
                continue
            other = by_id[target]
            if meta.adr_id not in other.supersedes:
                findings.append(
                    Finding(rel, meta.lines.get("superseded_by", 1), "ERROR",
                            "one-sided supersede link: {} Superseded-by {} but {} has no "
                            "Supersedes: {}".format(meta.adr_id, target, target, meta.adr_id))
                )
        for target in meta.amends:
            if target not in by_id:
                findings.append(Finding(rel, meta.lines.get("amends", 1), "ERROR",
                                        "Amends target {} does not exist".format(target)))
            elif by_id[target].status == "Superseded":
                findings.append(
                    Finding(rel, meta.lines.get("amends", 1), "ERROR",
                            "status/text mismatch: {} Amends {} whose Status is Superseded; "
                            "amend the superseding ADR instead".format(meta.adr_id, target))
                )
        if meta.status == "Superseded" and not meta.superseded_by:
            findings.append(
                Finding(rel, meta.lines.get("status", 1), "ERROR",
                        "status/text mismatch: Status is Superseded but Superseded-by is missing")
            )
        if meta.status != "Superseded" and meta.superseded_by:
            findings.append(
                Finding(rel, meta.lines.get("superseded_by", 1), "ERROR",
                        "status/text mismatch: Superseded-by is set but Status is {}".format(
                            meta.status or "missing"))
            )
        # A subsequent status-like line in the body is the legacy metadata form; catch it so a
        # file cannot carry two contradictory statuses.
        try:
            lines = (repo_root / rel).read_text(encoding="utf-8").splitlines()
        except (OSError, UnicodeDecodeError):
            lines = []
        header_end = len(lines)
        for index, line in enumerate(lines, start=1):
            stripped = line.lstrip()
            if stripped.startswith("## "):
                header_end = index - 1
                break
            if index <= max(meta.lines.values(), default=1):
                continue
            if stripped.startswith(("- Status:", "* Status:", "Status:")) and index > 20:
                findings.append(
                    Finding(rel, index, "ERROR",
                            "status/text mismatch: legacy Status line outside the metadata block")
                )
                break
        # Relative links in the metadata block (Evidence, Related, ...) must resolve.
        source = (repo_root / rel)
        for index, line in enumerate(lines[:header_end], start=1):
            for target in re.findall(r"\[[^\]]+\]\(([^)\s]+)\)", line):
                if re.match(r"^(?:[a-zA-Z][a-zA-Z0-9+.-]*:|//)", target):
                    continue
                path_part = target.split("#", 1)[0]
                if not path_part:
                    continue
                candidate = (source.parent / path_part).resolve()
                if not candidate.exists():
                    findings.append(
                        Finding(rel, index, "ERROR",
                                "broken metadata link '{}' (target does not exist)".format(target))
                    )

    for cycle in _find_cycles(metas):
        first = by_id.get(cycle[0])
        findings.append(
            Finding(
                first.rel_path if first else "decisions",
                first.lines.get("status", 1) if first else 1,
                "ERROR",
                "supersede/amend cycle: {}".format(" -> ".join(cycle)),
            )
        )

    # Generated README blocks must match the metadata. gen_adr_index.check() also reports parse
    # errors already collected above, so only add its stale/marker findings here.
    for problem in gen_adr_index.check(repo_root):
        if " is stale: " in problem or problem.endswith(" is missing"):
            findings.append(Finding("decisions", 1, "ERROR", problem))
        elif ".md: " in problem:
            path, _, message = problem.partition(": ")
            findings.append(Finding(path, 1, "ERROR", message))
        else:
            # Parse errors are already reported with their own file/line.
            if not any(problem == "{}:{} {}".format(f.file, f.line, f.message) for f in findings):
                findings.append(Finding("decisions", 1, "ERROR", problem))

    unique = sorted(set(findings))
    return unique, len(metas)


def format_finding(finding: Finding) -> str:
    return "{} {}:{} {}".format(finding.severity, finding.file, finding.line, finding.message)


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--repo-root", default=str(REPO_ROOT))
    parser.add_argument("--json", action="store_true", dest="as_json")
    args = parser.parse_args(argv)

    repo_root = Path(args.repo_root).resolve()
    if not (repo_root / "decisions").is_dir():
        print("error: no decisions directory under {}".format(repo_root), file=sys.stderr)
        return 2
    findings, count = collect_findings(repo_root)
    errors = [finding for finding in findings if finding.severity == "ERROR"]
    warnings = [finding for finding in findings if finding.severity == "WARN"]
    if args.as_json:
        payload = {
            "ok": not errors,
            "gate": "decisions",
            "adrs_checked": count,
            "errors": [finding.__dict__ for finding in errors],
            "warnings": [finding.__dict__ for finding in warnings],
        }
        print(json.dumps(payload, indent=2, sort_keys=True))
    else:
        for finding in findings:
            print(format_finding(finding))
        print("decisions gate: {} error(s), {} warning(s), {} ADR(s) checked".format(
            len(errors), len(warnings), count))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())

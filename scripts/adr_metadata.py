#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Shared ADR front-matter parsing and generated-index rendering (issue #1856).

ADR metadata is the bullet block directly under the ``# ADR-NNN: Title`` heading::

    # ADR-001: Vulkan 1.3 as the native rendering baseline

    - Status: Implemented
    - Date: 2026-11-07
    - Area: rendering
    - Issues: #18, #440
    - Supersedes: ADR-010
    - Superseded-by: ADR-040
    - Amends: ADR-024, ADR-002
    - Related: [ADR-002](ADR-002-...md) ...
    - Evidence: ...

The machine fields (``Status``, ``Date``, ``Area``, ``Issues``, ``Supersedes``, ``Superseded-by``,
``Amends``) are single-line. ``Status`` is one fixed-set word (Proposed, Accepted, Implemented,
Deferred, Superseded, Withdrawn), ``Date`` is ISO ``YYYY-MM-DD``, ``Area`` is one of ``AREAS``,
``Issues`` is a comma-separated list of GitHub issue numbers (``none`` when empty), and the three
relation fields list ``ADR-NNN`` ids (``none`` when empty). Free fields (``Related``, ``History``,
``Terms``, ``Evidence``, ...) may wrap onto indented continuation lines and are ignored by the
metadata generator except ``Related`` whose ADR ids feed the generated dependency graph.

Only the Python standard library is used, and all output is deterministic (sorted by ADR number).
"""

from __future__ import annotations

import re
from dataclasses import dataclass, field
from datetime import date as date_type
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

SCRIPT_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPT_DIR.parent

VALID_STATUSES: Tuple[str, ...] = (
    "Proposed",
    "Accepted",
    "Implemented",
    "Deferred",
    "Superseded",
    "Withdrawn",
)

# Subsystem areas used by the generated index and (step 3) one decision register per area.
AREAS: Tuple[str, ...] = (
    "animation",
    "app-framework",
    "compiler",
    "components",
    "design-time",
    "governance",
    "layout",
    "media",
    "platform",
    "rendering",
    "runtime",
    "styling",
    "tooling",
)

MACHINE_FIELDS: Tuple[str, ...] = (
    "status",
    "date",
    "area",
    "issues",
    "supersedes",
    "superseded_by",
    "amends",
    "evidence",
)

GEN_INDEX_START = "<!-- generated:adr-index:start -->"
GEN_INDEX_END = "<!-- generated:adr-index:end -->"
GEN_GRAPH_START = "<!-- generated:adr-graph:start -->"
GEN_GRAPH_END = "<!-- generated:adr-graph:end -->"
GEN_REGISTER_START = "<!-- generated:register-decisions:start -->"
GEN_REGISTER_END = "<!-- generated:register-decisions:end -->"
REGISTERS_REL = "decisions/registers"

HEADING_RE = re.compile(r"^#\s+ADR-(\d{3})\s*:\s*(.*?)\s*$")
PATH_ID_RE = re.compile(r"^ADR-(\d{3})(?:-|$)")
FIELD_RE = re.compile(r"^\s{0,3}(?:[-*]\s+)?([A-Za-z][A-Za-z0-9 _-]*):\s*(.*)$")
ADR_ID_RE = re.compile(r"\bADR-(\d{3})\b")
ISSUE_RE = re.compile(r"^#(\d+)$")
DATE_RE = re.compile(r"^\d{4}-\d{2}-\d{2}$")


@dataclass(frozen=True, order=True)
class AdrIssue:
    file: str
    line: int
    message: str


@dataclass
class AdrMetadata:
    adr_id: str
    number: int
    title: str
    rel_path: str
    status: str = ""
    date: str = ""
    area: str = ""
    issues: List[int] = field(default_factory=list)
    supersedes: List[str] = field(default_factory=list)
    superseded_by: List[str] = field(default_factory=list)
    amends: List[str] = field(default_factory=list)
    related: List[str] = field(default_factory=list)
    evidence: str = ""
    lines: Dict[str, int] = field(default_factory=dict)
    errors: List[AdrIssue] = field(default_factory=list)

    def link_from_decisions(self) -> str:
        return self.rel_path[len("decisions/"):] if self.rel_path.startswith("decisions/") else self.rel_path


def normalize_key(raw: str) -> str:
    return re.sub(r"[\s-]+", "_", raw.strip().lower())


def _clean_value(raw: str) -> str:
    return raw.strip()


def parse_adr_list(value: str, file: str, line: int, errors: List[AdrIssue]) -> List[str]:
    text = _clean_value(value)
    if text.lower() in ("", "none", "—", "-"):
        return []
    ids: List[str] = []
    for token in (part.strip() for part in text.split(",")):
        if not token:
            continue
        match = re.match(r"^ADR-(\d{3})$", token)
        if not match:
            errors.append(
                AdrIssue(file, line, "invalid ADR id '{}' in metadata list (expected ADR-NNN)".format(token))
            )
            continue
        adr_id = "ADR-{}".format(match.group(1))
        if adr_id not in ids:
            ids.append(adr_id)
    return sorted(ids, key=lambda item: int(item[4:]))


def parse_issue_list(value: str, file: str, line: int, errors: List[AdrIssue]) -> List[int]:
    text = _clean_value(value)
    if text.lower() in ("", "none", "—", "-"):
        return []
    numbers: List[int] = []
    for token in (part.strip() for part in text.split(",")):
        if not token:
            continue
        match = ISSUE_RE.match(token)
        if not match:
            errors.append(
                AdrIssue(file, line, "invalid issue '{}' in Issues (expected #number)".format(token))
            )
            continue
        number = int(match.group(1))
        if number not in numbers:
            numbers.append(number)
    return sorted(numbers)


def _adr_id_from_path(path: Path, decisions_dir: Path) -> Optional[str]:
    rel = path.resolve().relative_to(decisions_dir.resolve())
    first = rel.parts[0]
    match = PATH_ID_RE.match(first)
    if match:
        return "ADR-{}".format(match.group(1))
    return None


def adr_paths(decisions_dir: Path) -> List[Path]:
    """Every ADR document: ``ADR-*.md`` files plus folder ADRs ``ADR-*/README.md``."""
    if not decisions_dir.is_dir():
        return []
    paths: List[Path] = []
    paths.extend(path for path in decisions_dir.glob("ADR-*.md") if path.is_file())
    paths.extend(
        path / "README.md"
        for path in decisions_dir.glob("ADR-*")
        if path.is_dir() and (path / "README.md").is_file()
    )
    return sorted(paths, key=lambda path: str(path))


def discover_adrs(repo_root: Path) -> List[Path]:
    return adr_paths(repo_root / "decisions")


def parse_adr(path: Path, repo_root: Path) -> AdrMetadata:
    decisions_dir = (repo_root / "decisions").resolve()
    rel = path.resolve().relative_to(repo_root.resolve()).as_posix()
    path_id = _adr_id_from_path(path, decisions_dir)
    if path_id is None:
        path_id = "UNKNOWN"
    meta = AdrMetadata(adr_id=path_id, number=int(path_id[4:]) if path_id != "UNKNOWN" else 0,
                       title="", rel_path=rel)
    try:
        text = path.read_text(encoding="utf-8")
    except UnicodeDecodeError:
        meta.errors.append(AdrIssue(rel, 1, "file is not valid UTF-8"))
        return meta
    lines = text.splitlines()
    first_index: Optional[int] = None
    for index, line in enumerate(lines):
        if line.strip():
            first_index = index
            break
    if first_index is None:
        meta.errors.append(AdrIssue(rel, 1, "ADR is empty"))
        return meta
    first_line = lines[first_index]
    heading = HEADING_RE.match(first_line)
    if heading:
        heading_id = "ADR-{}".format(heading.group(1))
        meta.title = heading.group(2).strip()
        if heading_id != path_id:
            meta.errors.append(
                AdrIssue(
                    rel,
                    first_index + 1,
                    "heading id {} does not match path id {}".format(heading_id, path_id),
                )
            )
    else:
        meta.errors.append(
            AdrIssue(rel, first_index + 1, "ADR must start with an '# ADR-NNN: Title' heading")
        )
        stripped = first_line.strip()
        meta.title = stripped[2:].strip() if stripped.startswith("# ") else stripped

    # Front matter is the field block after the heading and before the first level-2 heading.
    header_end = len(lines)
    for index in range(first_index + 1, len(lines)):
        if lines[index].startswith("## "):
            header_end = index
            break
    fields: List[Tuple[str, str, int, List[str]]] = []  # key, value, line, continuation lines
    for index in range(first_index + 1, header_end):
        line = lines[index]
        match = FIELD_RE.match(line)
        if match:
            key = normalize_key(match.group(1))
            fields.append((key, match.group(2).strip(), index + 1, []))
            continue
        if fields and line.strip() and (line.startswith(" ") or line.startswith("\t")):
            fields[-1][3].append(line.strip())
        elif fields and not line.strip():
            continue
        elif fields and line.strip():
            # A prose line in the header before Context is not metadata; stop collecting.
            continue

    seen: Dict[str, int] = {}
    for key, value, line_no, continuations in fields:
        if key in seen and key in MACHINE_FIELDS:
            meta.errors.append(
                AdrIssue(rel, line_no, "duplicate '{}' metadata field (first at line {})".format(key, seen[key]))
            )
            continue
        if key in MACHINE_FIELDS and key not in seen:
            seen[key] = line_no
        if key == "status":
            if continuations:
                meta.errors.append(AdrIssue(rel, line_no, "Status must be a single line"))
            meta.status = value
            meta.lines["status"] = line_no
        elif key == "date":
            if continuations:
                meta.errors.append(AdrIssue(rel, line_no, "Date must be a single line"))
            meta.date = value.split()[0] if value else ""
            meta.lines["date"] = line_no
        elif key == "area":
            if continuations:
                meta.errors.append(AdrIssue(rel, line_no, "Area must be a single line"))
            meta.area = value.lower()
            meta.lines["area"] = line_no
        elif key == "issues":
            if continuations:
                meta.errors.append(AdrIssue(rel, line_no, "Issues must be a single line"))
            meta.issues = parse_issue_list(value, rel, line_no, meta.errors)
            meta.lines["issues"] = line_no
        elif key == "supersedes":
            if continuations:
                meta.errors.append(AdrIssue(rel, line_no, "Supersedes must be a single line"))
            meta.supersedes = parse_adr_list(value, rel, line_no, meta.errors)
            meta.lines["supersedes"] = line_no
        elif key == "superseded_by":
            if continuations:
                meta.errors.append(AdrIssue(rel, line_no, "Superseded-by must be a single line"))
            meta.superseded_by = parse_adr_list(value, rel, line_no, meta.errors)
            meta.lines["superseded_by"] = line_no
        elif key == "amends":
            if continuations:
                meta.errors.append(AdrIssue(rel, line_no, "Amends must be a single line"))
            meta.amends = parse_adr_list(value, rel, line_no, meta.errors)
            meta.lines["amends"] = line_no
        elif key == "evidence":
            if continuations:
                meta.errors.append(AdrIssue(rel, line_no, "Evidence must be one line"))
            meta.evidence = value
            meta.lines["evidence"] = line_no
        elif key == "related":
            joined = " ".join([value, *continuations])
            for match in ADR_ID_RE.finditer(joined):
                other = "ADR-{}".format(match.group(1))
                if other != meta.adr_id and other not in meta.related:
                    meta.related.append(other)
    meta.related.sort(key=lambda item: int(item[4:]))
    return meta


def validate_metadata(meta: AdrMetadata) -> None:
    rel = meta.rel_path
    for key in ("status", "date", "area", "issues", "evidence"):
        if key not in meta.lines:
            meta.errors.append(AdrIssue(rel, 1, "ADR is missing the '- {}:' metadata field".format(key.capitalize())))
    if "evidence" in meta.lines and meta.evidence and "](" not in meta.evidence:
        meta.errors.append(
            AdrIssue(rel, meta.lines["evidence"], "Evidence must include a one-line link to code, test, owner record or design note")
        )
    if meta.status and meta.status not in VALID_STATUSES:
        meta.errors.append(
            AdrIssue(
                rel,
                meta.lines.get("status", 1),
                "invalid Status '{}' (expected one of: {})".format(meta.status, ", ".join(VALID_STATUSES)),
            )
        )
    if meta.date:
        if not DATE_RE.match(meta.date):
            meta.errors.append(
                AdrIssue(rel, meta.lines.get("date", 1), "invalid Date '{}' (expected YYYY-MM-DD)".format(meta.date))
            )
        else:
            try:
                date_type.fromisoformat(meta.date)
            except ValueError:
                meta.errors.append(AdrIssue(rel, meta.lines.get("date", 1), "invalid calendar Date '{}'".format(meta.date)))
    if meta.area and meta.area not in AREAS:
        meta.errors.append(
            AdrIssue(
                rel,
                meta.lines.get("area", 1),
                "invalid Area '{}' (expected one of: {})".format(meta.area, ", ".join(AREAS)),
            )
        )
    for field_name in ("supersedes", "superseded_by", "amends"):
        ids = getattr(meta, field_name)
        if meta.adr_id in ids:
            meta.errors.append(
                AdrIssue(rel, meta.lines.get(field_name, 1), "{} cannot name the ADR itself".format(field_name))
            )


def load_adrs(repo_root: Path) -> List[AdrMetadata]:
    metas: List[AdrMetadata] = []
    seen_ids: Dict[str, str] = {}
    for path in discover_adrs(repo_root):
        meta = parse_adr(path, repo_root)
        validate_metadata(meta)
        if meta.adr_id in seen_ids:
            meta.errors.append(
                AdrIssue(meta.rel_path, 1, "duplicate ADR id {} (also {})".format(meta.adr_id, seen_ids[meta.adr_id]))
            )
        else:
            seen_ids[meta.adr_id] = meta.rel_path
        metas.append(meta)
    metas.sort(key=lambda item: (item.number, item.rel_path))
    return metas


def _escape_cell(text: str) -> str:
    return text.replace("|", "\\|").replace("\n", " ").strip()


def render_index_block(metas: Sequence[AdrMetadata]) -> str:
    lines = ["| ADR | Title | Status | Area |", "|---|---|---|---|"]
    for meta in sorted(metas, key=lambda item: item.number):
        lines.append(
            "| [{}]({}) | {} | {} | {} |".format(
                meta.adr_id,
                meta.link_from_decisions(),
                _escape_cell(meta.title),
                meta.status or "?",
                meta.area or "?",
            )
        )
    return "\n".join(lines)


def render_graph_block(metas: Sequence[AdrMetadata]) -> str:
    by_id = {meta.adr_id: meta for meta in metas}
    amended_by: Dict[str, List[str]] = {meta.adr_id: [] for meta in metas}
    superseded_by_derived: Dict[str, List[str]] = {meta.adr_id: [] for meta in metas}
    for meta in metas:
        for target in meta.amends:
            if target in amended_by:
                amended_by[target].append(meta.adr_id)
        for target in meta.supersedes:
            if target in superseded_by_derived:
                superseded_by_derived[target].append(meta.adr_id)
    lines: List[str] = []
    for meta in sorted(metas, key=lambda item: item.number):
        parts: List[str] = []
        if meta.supersedes:
            parts.append("supersedes " + ", ".join(meta.supersedes))
        superseded_by = sorted(set(meta.superseded_by) | set(superseded_by_derived[meta.adr_id]),
                               key=lambda item: int(item[4:]))
        if superseded_by:
            parts.append("superseded by " + ", ".join(superseded_by))
        if meta.amends:
            parts.append("amends " + ", ".join(meta.amends))
        if amended_by[meta.adr_id]:
            parts.append("amended by " + ", ".join(sorted(set(amended_by[meta.adr_id]),
                                                         key=lambda item: int(item[4:]))))
        relation_ids = set(meta.supersedes) | set(meta.superseded_by) | set(meta.amends)
        related = [item for item in meta.related if item not in relation_ids and item in by_id]
        if related:
            parts.append("links " + ", ".join(related))
        detail = "; ".join(parts) if parts else "no ADR links"
        lines.append("- **{}** ({}): {}".format(meta.adr_id, meta.area or "?", detail))
    return "\n".join(lines)


def render_blocks(metas: Sequence[AdrMetadata]) -> Tuple[str, str]:
    return render_index_block(metas), render_graph_block(metas)


def replace_block(text: str, start: str, end: str, body: str) -> str:
    start_at = text.find(start)
    end_at = text.find(end, start_at + len(start)) if start_at != -1 else -1
    if start_at == -1 or end_at == -1:
        raise ValueError("generated block markers not found: {} ... {}".format(start, end))
    replacement = start + "\n" + body + "\n" + end
    return text[:start_at] + replacement + text[end_at + len(end):]


def apply_generated_blocks(readme_text: str, metas: Sequence[AdrMetadata]) -> str:
    index_body, graph_body = render_blocks(metas)
    updated = replace_block(readme_text, GEN_INDEX_START, GEN_INDEX_END, index_body)
    return replace_block(updated, GEN_GRAPH_START, GEN_GRAPH_END, graph_body)


def register_rel(area: str) -> str:
    return "{}/{}.md".format(REGISTERS_REL, area)


def register_areas(metas: Sequence[AdrMetadata]) -> Tuple[str, ...]:
    present = {meta.area for meta in metas if meta.area in AREAS}
    return tuple(area for area in AREAS if area in present)


def render_register_block(metas: Sequence[AdrMetadata], area: str) -> str:
    scoped = sorted((meta for meta in metas if meta.area == area), key=lambda item: item.number)
    amended_by: Dict[str, List[str]] = {}
    for meta in metas:
        for target in meta.amends:
            amended_by.setdefault(target, []).append(meta.adr_id)
    sections = (
        ("In force", ("Implemented", "Accepted")),
        ("Proposed", ("Proposed",)),
        ("Deferred", ("Deferred",)),
        ("Superseded or withdrawn", ("Superseded", "Withdrawn")),
    )
    lines: List[str] = []
    for label, statuses in sections:
        entries: List[str] = []
        for meta in scoped:
            if meta.status not in statuses:
                continue
            relations: List[str] = []
            if meta.supersedes:
                relations.append("supersedes " + ", ".join(meta.supersedes))
            if meta.superseded_by:
                relations.append("superseded by " + ", ".join(meta.superseded_by))
            if meta.amends:
                relations.append("amends " + ", ".join(meta.amends))
            targets = sorted(set(amended_by.get(meta.adr_id, ())), key=lambda item: int(item[4:]))
            if targets:
                relations.append("amended by " + ", ".join(targets))
            suffix = " ({})".format("; ".join(relations)) if relations else ""
            entries.append(
                "- [{}](../{}) — {} — **{}**{}.".format(
                    meta.adr_id, meta.link_from_decisions(), meta.title, meta.status, suffix
                )
            )
        if entries:
            if lines:
                lines.append("")
            lines.append("### " + label)
            lines.append("")
            lines.extend(entries)
    return "\n".join(lines)


def apply_register_block(text: str, metas: Sequence[AdrMetadata], area: str) -> str:
    return replace_block(
        text, GEN_REGISTER_START, GEN_REGISTER_END, render_register_block(metas, area)
    )

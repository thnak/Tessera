#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Validate the chart API coverage matrix and print its totals.

The matrix (tools/chart-api-coverage.csv) has one row per option key path of the reference options
object (the public ApexCharts options, used as a design reference only) and says, for each key,
whether the C++ `ChartSpec` API and the typed TSX `<Chart type options series />` record props
(ADR-103) support it. See docs/design/chart-api-coverage.md.

Checks (each failure is an error and the exit code is 1):
  * the header is exactly the expected columns
  * every key is non-empty and unique, and its group is the key's top-level group
    (plotOptions keys use plotOptions.<type>; chart.type=<value> rows belong to chart)
  * cpp_status and tsx_status are one of supported, partial, unsupported, na
  * a supported or partial row names its evidence (a test file or a symbol)
  * an na row says why in the note, and na is the same in both columns
  * TSX cannot be ahead of C++: a TSX supported or partial row needs a supported or partial C++ row
  * our_cpp is non-empty (use n/a when there is nothing)

Low coverage is not an error. The exit code is 0 when the file is valid, 1 when it has errors,
2 when the file cannot be read.

Usage:
  python -B scripts/chart_api_coverage.py
  python -B scripts/chart_api_coverage.py --csv path/to/file.csv
  python -B scripts/chart_api_coverage.py --markdown      # the totals table for the design note
  python -B scripts/chart_api_coverage.py --unsupported   # list the unsupported keys with notes
"""

from __future__ import annotations

import argparse
import csv
import sys
from collections import Counter, OrderedDict
from pathlib import Path
from typing import Dict, Iterable, List, Sequence, Tuple

REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_CSV = REPO_ROOT / "tools" / "chart-api-coverage.csv"

COLUMNS = ("key", "group", "our_cpp", "cpp_status", "tsx_status", "evidence", "note")
STATUSES = ("supported", "partial", "unsupported", "na")
EVIDENCE_STATUSES = ("supported", "partial")


def group_of(key: str) -> str:
    """The group a key belongs to: its first segment, plotOptions.<type> for plotOptions."""
    if key.startswith("chart.type="):
        return "chart"
    parts = key.split(".")
    if parts[0] == "plotOptions" and len(parts) > 1:
        return "plotOptions." + parts[1]
    return parts[0]


def read_rows(path: Path) -> Tuple[List[str], List[Dict[str, str]]]:
    with path.open("r", encoding="utf-8", newline="") as handle:
        reader = csv.DictReader(handle)
        header = list(reader.fieldnames or [])
        rows = [dict(row) for row in reader]
    return header, rows


def validate(header: Sequence[str], rows: Sequence[Dict[str, str]]) -> List[str]:
    errors: List[str] = []
    if tuple(header) != COLUMNS:
        errors.append("header must be exactly: " + ",".join(COLUMNS) + " (found: " + ",".join(header) + ")")
        return errors
    seen: Dict[str, int] = {}
    for index, row in enumerate(rows, start=2):  # line 1 is the header
        key = (row.get("key") or "").strip()
        where = f"line {index} ({key or '<empty key>'})"
        if not key:
            errors.append(f"{where}: key is empty")
            continue
        if key in seen:
            errors.append(f"{where}: duplicate key, first on line {seen[key]}")
        seen.setdefault(key, index)
        if (row.get("group") or "") != group_of(key):
            errors.append(f"{where}: group must be {group_of(key)!r}, found {row.get('group')!r}")
        if not (row.get("our_cpp") or "").strip():
            errors.append(f"{where}: our_cpp is empty (use n/a)")
        cpp = (row.get("cpp_status") or "").strip()
        tsx = (row.get("tsx_status") or "").strip()
        ok = True
        for column, value in (("cpp_status", cpp), ("tsx_status", tsx)):
            if value not in STATUSES:
                errors.append(f"{where}: {column} {value!r} is not one of {', '.join(STATUSES)}")
                ok = False
        if not ok:
            continue
        if (cpp in EVIDENCE_STATUSES or tsx in EVIDENCE_STATUSES) and not (row.get("evidence") or "").strip():
            errors.append(f"{where}: a supported or partial row needs evidence (a test file or symbol)")
        if (cpp == "na" or tsx == "na") and not (row.get("note") or "").strip():
            errors.append(f"{where}: an na row needs a note that says why")
        if (cpp == "na") != (tsx == "na"):
            errors.append(f"{where}: na must be the same in both columns")
        if tsx in EVIDENCE_STATUSES and cpp not in EVIDENCE_STATUSES:
            errors.append(f"{where}: TSX is {tsx} but C++ is {cpp}; TSX cannot be ahead of C++")
    return errors


def tally(rows: Iterable[Dict[str, str]], column: str) -> "OrderedDict[str, Counter]":
    """Per group counts of one status column, groups in file order, plus a TOTAL entry."""
    groups: "OrderedDict[str, Counter]" = OrderedDict()
    total: Counter = Counter()
    for row in rows:
        status = row[column].strip()
        groups.setdefault(row["group"], Counter())[status] += 1
        total[status] += 1
    groups["TOTAL"] = total
    return groups


def percent(part: int, whole: int) -> float:
    return 100.0 * part / whole if whole else 0.0


def coverage(counts: Counter) -> Tuple[int, float, float]:
    """(applicable keys, supported percent, supported-or-partial percent); na is excluded."""
    applicable = sum(counts[s] for s in STATUSES if s != "na")
    return (
        applicable,
        percent(counts["supported"], applicable),
        percent(counts["supported"] + counts["partial"], applicable),
    )


def format_table(rows: Sequence[Dict[str, str]], column: str, title: str) -> str:
    groups = tally(rows, column)
    width = max(len(name) for name in groups)
    lines = [
        title,
        f"{'group'.ljust(width)}  {'supported':>9}  {'partial':>7}  {'unsupported':>11}  {'na':>4}"
        f"  {'total':>5}  {'sup %':>6}  {'sup+part %':>10}",
    ]
    for name, counts in groups.items():
        applicable, sup_pct, both_pct = coverage(counts)
        total = sum(counts.values())
        if name == "TOTAL":
            lines.append("-" * len(lines[1]))
        lines.append(
            f"{name.ljust(width)}  {counts['supported']:>9}  {counts['partial']:>7}"
            f"  {counts['unsupported']:>11}  {counts['na']:>4}  {total:>5}  {sup_pct:>5.1f}%  {both_pct:>9.1f}%"
        )
    return "\n".join(lines)


def format_markdown(rows: Sequence[Dict[str, str]]) -> str:
    cpp = tally(rows, "cpp_status")
    tsx = tally(rows, "tsx_status")
    lines = [
        "| Group | Keys | C++ sup | C++ part | C++ unsup | C++ na | TSX sup | TSX part | TSX unsup |",
        "| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |",
    ]
    for name, counts in cpp.items():
        other = tsx[name]
        label = "**Total**" if name == "TOTAL" else f"`{name}`"
        lines.append(
            f"| {label} | {sum(counts.values())} | {counts['supported']} | {counts['partial']}"
            f" | {counts['unsupported']} | {counts['na']} | {other['supported']} | {other['partial']}"
            f" | {other['unsupported']} |"
        )
    for label, groups in (("C++", cpp), ("TSX", tsx)):
        applicable, sup_pct, both_pct = coverage(groups["TOTAL"])
        lines.append("")
        lines.append(
            f"{label}: {sup_pct:.1f}% supported, {both_pct:.1f}% supported or partial, of {applicable} applicable keys."
        )
    return "\n".join(lines)


def format_unsupported(rows: Sequence[Dict[str, str]]) -> str:
    lines = []
    for row in rows:
        if row["cpp_status"] == "unsupported":
            lines.append(f"{row['key']}\t{row['note']}")
    return "\n".join(lines)


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--csv", type=Path, default=DEFAULT_CSV, help="the matrix file (default: %(default)s)")
    parser.add_argument("--markdown", action="store_true", help="print the totals as a Markdown table")
    parser.add_argument("--unsupported", action="store_true", help="print the C++ unsupported keys and notes")
    args = parser.parse_args(argv)

    try:
        header, rows = read_rows(args.csv)
    except (OSError, UnicodeDecodeError, csv.Error) as error:
        print(f"chart-api-coverage: cannot read {args.csv}: {error}", file=sys.stderr)
        return 2

    errors = validate(header, rows)
    if errors:
        print(f"chart-api-coverage: {len(errors)} error(s) in {args.csv}", file=sys.stderr)
        for error in errors:
            print("  " + error, file=sys.stderr)
        return 1

    if args.markdown:
        print(format_markdown(rows))
    elif args.unsupported:
        print(format_unsupported(rows))
    else:
        print(f"chart-api-coverage: {len(rows)} keys, valid")
        print(format_table(rows, "cpp_status", "C++ (ChartSpec and the rasters)"))
        print()
        print(format_table(rows, "tsx_status", "TSX (<Chart type options series /> record props)"))
    return 0


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Self-tests for scripts/chart_api_coverage.py (the chart API coverage matrix gate).

    python -B -m unittest discover -s scripts/tests -p "test_*.py" -v

Each test writes a small matrix into a temporary directory and checks one rule: the shipped file is
valid, duplicate keys, bad statuses, missing evidence, a bad group, an na row without a reason, and
TSX ahead of C++ are errors, low coverage is not, and the counts and percentages are right.
"""

from __future__ import annotations

import csv
import io
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TESTS_DIR = Path(__file__).resolve().parent
SCRIPTS_DIR = TESTS_DIR.parent
SCRIPT = SCRIPTS_DIR / "chart_api_coverage.py"
sys.path.insert(0, str(SCRIPTS_DIR))

import chart_api_coverage as matrix  # noqa: E402

HEADER = list(matrix.COLUMNS)


def row(key, group, cpp="supported", tsx="unsupported", evidence="t.cpp", note="", our="X::y"):
    return {
        "key": key,
        "group": group,
        "our_cpp": our,
        "cpp_status": cpp,
        "tsx_status": tsx,
        "evidence": evidence,
        "note": note,
    }


class ChartApiCoverageTests(unittest.TestCase):
    def setUp(self) -> None:
        self._temp = tempfile.TemporaryDirectory()
        self.dir = Path(self._temp.name)

    def tearDown(self) -> None:
        self._temp.cleanup()

    def write_csv(self, rows, header=None) -> Path:
        path = self.dir / "matrix.csv"
        with path.open("w", encoding="utf-8", newline="") as handle:
            writer = csv.DictWriter(handle, fieldnames=header or HEADER)
            writer.writeheader()
            writer.writerows(rows)
        return path

    def run_script(self, path: Path, *extra: str) -> subprocess.CompletedProcess:
        return subprocess.run(
            [sys.executable, "-B", str(SCRIPT), "--csv", str(path), *extra],
            capture_output=True,
            text=True,
            encoding="utf-8",
        )

    def errors(self, rows):
        return matrix.validate(HEADER, rows)

    def test_shipped_matrix_is_valid(self) -> None:
        result = subprocess.run(
            [sys.executable, "-B", str(SCRIPT)], capture_output=True, text=True, encoding="utf-8"
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("TOTAL", result.stdout)

    def test_valid_rows_have_no_errors(self) -> None:
        rows = [
            row("xaxis.tickAmount", "xaxis", "supported", "supported"),
            row("legend.floating", "legend", "unsupported", "unsupported", evidence=""),
            row("chart.nonce", "chart", "na", "na", evidence="", note="CSP nonce, browser only"),
        ]
        self.assertEqual(self.errors(rows), [])

    def test_duplicate_key(self) -> None:
        rows = [row("a.b", "a"), row("a.b", "a")]
        self.assertTrue(any("duplicate key" in e for e in self.errors(rows)))

    def test_unknown_status(self) -> None:
        rows = [row("a.b", "a", cpp="done")]
        self.assertTrue(any("not one of" in e for e in self.errors(rows)))

    def test_evidence_required_for_supported_and_partial(self) -> None:
        for status in ("supported", "partial"):
            rows = [row("a.b", "a", cpp=status, evidence="")]
            self.assertTrue(any("needs evidence" in e for e in self.errors(rows)), status)
        rows = [row("a.b", "a", cpp="unsupported", tsx="unsupported", evidence="")]
        self.assertEqual(self.errors(rows), [])

    def test_group_must_match_the_key(self) -> None:
        self.assertEqual(matrix.group_of("plotOptions.bar.horizontal"), "plotOptions.bar")
        self.assertEqual(matrix.group_of("chart.type=line"), "chart")
        self.assertEqual(matrix.group_of("chart.animations.enabled"), "chart")
        rows = [row("plotOptions.bar.horizontal", "plotOptions")]
        self.assertTrue(any("group must be" in e for e in self.errors(rows)))

    def test_na_needs_a_note_and_must_match(self) -> None:
        rows = [row("chart.nonce", "chart", "na", "na", evidence="", note="")]
        self.assertTrue(any("needs a note" in e for e in self.errors(rows)))
        rows = [row("chart.nonce", "chart", "na", "unsupported", evidence="", note="browser only")]
        self.assertTrue(any("same in both columns" in e for e in self.errors(rows)))

    def test_tsx_cannot_be_ahead_of_cpp(self) -> None:
        rows = [row("a.b", "a", cpp="unsupported", tsx="supported")]
        self.assertTrue(any("ahead of C++" in e for e in self.errors(rows)))

    def test_header_must_match(self) -> None:
        errors = matrix.validate(["key", "group"], [])
        self.assertEqual(len(errors), 1)
        self.assertIn("header must be exactly", errors[0])

    def test_exit_codes(self) -> None:
        good = self.write_csv([row("a.b", "a", "unsupported", "unsupported", evidence="")])
        self.assertEqual(self.run_script(good).returncode, 0, "low coverage is not an error")
        bad = self.write_csv([row("a.b", "a"), row("a.b", "a")])
        result = self.run_script(bad)
        self.assertEqual(result.returncode, 1)
        self.assertIn("duplicate key", result.stderr)
        self.assertEqual(self.run_script(self.dir / "missing.csv").returncode, 2)

    def test_counts_and_percentages(self) -> None:
        rows = [
            row("a.one", "a", "supported", "supported"),
            row("a.two", "a", "partial", "unsupported"),
            row("a.three", "a", "unsupported", "unsupported", evidence=""),
            row("a.four", "a", "na", "na", evidence="", note="browser only"),
            row("b.one", "b", "supported", "unsupported"),
        ]
        self.assertEqual(self.errors(rows), [])
        cpp = matrix.tally(rows, "cpp_status")
        self.assertEqual(list(cpp), ["a", "b", "TOTAL"])
        self.assertEqual(cpp["a"]["partial"], 1)
        self.assertEqual(cpp["TOTAL"]["supported"], 2)
        # na is not applicable: 4 applicable keys, 2 supported, 1 partial.
        applicable, sup, both = matrix.coverage(cpp["TOTAL"])
        self.assertEqual(applicable, 4)
        self.assertAlmostEqual(sup, 50.0)
        self.assertAlmostEqual(both, 75.0)
        tsx = matrix.tally(rows, "tsx_status")
        self.assertEqual(tsx["TOTAL"]["supported"], 1)
        table = matrix.format_table(rows, "cpp_status", "C++")
        self.assertIn("TOTAL", table)
        self.assertIn("50.0%", table)

    def test_markdown_and_unsupported_listing(self) -> None:
        rows = [
            row("a.one", "a", "supported", "supported"),
            row("a.two", "a", "unsupported", "unsupported", evidence="", note="planned"),
        ]
        markdown = matrix.format_markdown(rows)
        self.assertIn("| **Total** | 2 | 1 | 0 | 1 | 0 | 1 | 0 | 1 |", markdown)
        self.assertEqual(matrix.format_unsupported(rows), "a.two\tplanned")


if __name__ == "__main__":
    unittest.main()

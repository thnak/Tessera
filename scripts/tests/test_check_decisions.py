#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Fixture-based self-tests for scripts/check_decisions.py and scripts/gen_adr_index.py.

    python -B -m unittest discover -s scripts/tests -p "test_*.py" -v

Each test copies the clean fixture tree to a temporary directory and mutates one thing, so the
assertions cover one ADR metadata violation class at a time (and the clean tree itself stays green).
"""

from __future__ import annotations

import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TESTS_DIR = Path(__file__).resolve().parent
SCRIPTS_DIR = TESTS_DIR.parent
REPO_ROOT = SCRIPTS_DIR.parent
CHECK = SCRIPTS_DIR / "check_decisions.py"
GEN = SCRIPTS_DIR / "gen_adr_index.py"
FIXTURE = TESTS_DIR / "fixtures" / "decisions" / "clean"
README = "decisions/README.md"


class DecisionsGateTests(unittest.TestCase):
    def setUp(self) -> None:
        self._temp = tempfile.TemporaryDirectory()
        self.root = Path(self._temp.name) / "repo"
        shutil.copytree(FIXTURE, self.root)

    def tearDown(self) -> None:
        self._temp.cleanup()

    def run_check(self, *extra: str) -> subprocess.CompletedProcess:
        return subprocess.run(
            [sys.executable, "-B", str(CHECK), "--repo-root", str(self.root), *extra],
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            cwd=str(self.root),
        )

    def run_gen(self, *args: str) -> subprocess.CompletedProcess:
        return subprocess.run(
            [sys.executable, "-B", str(GEN), "--repo-root", str(self.root), *args],
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            cwd=str(self.root),
        )

    def read(self, relative: str) -> str:
        return (self.root / relative).read_text(encoding="utf-8")

    def write(self, relative: str, text: str) -> None:
        (self.root / relative).write_text(text, encoding="utf-8")

    def replace(self, relative: str, old: str, new: str) -> None:
        text = self.read(relative)
        self.assertIn(old, text)
        self.write(relative, text.replace(old, new, 1))

    def regenerate(self) -> None:
        result = self.run_gen("--write")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_clean_tree_passes(self) -> None:
        result = self.run_check()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("0 error(s), 0 warning(s), 5 ADR(s) checked", result.stdout)
        generated = self.run_gen("--check")
        self.assertEqual(generated.returncode, 0, generated.stdout + generated.stderr)

    def test_json_report_is_machine_readable(self) -> None:
        result = self.run_check("--json")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        payload = json.loads(result.stdout)
        self.assertTrue(payload["ok"])
        self.assertEqual(payload["gate"], "decisions")
        self.assertEqual(payload["adrs_checked"], 5)
        self.assertEqual(payload["errors"], [])

    def test_missing_status_field_is_an_error(self) -> None:
        self.replace("decisions/ADR-001-first.md", "- Status: Implemented\n", "")
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("missing the '- Status:' metadata field", result.stdout)

    def test_missing_or_linkless_evidence_is_an_error(self) -> None:
        self.replace("decisions/ADR-001-first.md", "- Evidence: [fixture](ADR-002-second.md) proves the fixture status.\n", "")
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("missing the '- Evidence:' metadata field", result.stdout)
        self.replace(
            "decisions/ADR-002-second.md",
            "- Evidence: [fixture](ADR-001-first.md) proves the fixture status.",
            "- Evidence: no link here",
        )
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("Evidence must include a one-line link", result.stdout)

    def test_unknown_status_value_is_an_error(self) -> None:
        self.replace("decisions/ADR-001-first.md", "- Status: Implemented", "- Status: Accepted (deferred)")
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("invalid Status 'Accepted (deferred)'", result.stdout)

    def test_invalid_date_area_and_issues_are_errors(self) -> None:
        self.replace("decisions/ADR-001-first.md", "- Date: 2026-01-01", "- Date: 2026-13-40")
        self.replace("decisions/ADR-001-first.md", "- Area: rendering", "- Area: widgets")
        self.replace("decisions/ADR-001-first.md", "- Issues: #12, #34", "- Issues: 12")
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("invalid calendar Date", result.stdout)
        self.assertIn("invalid Area 'widgets'", result.stdout)
        self.assertIn("invalid issue '12'", result.stdout)

    def test_heading_id_must_match_path_id(self) -> None:
        self.replace("decisions/ADR-002-second.md", "# ADR-002: Second", "# ADR-009: Second")
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("heading id ADR-009 does not match path id ADR-002", result.stdout)

    def test_duplicate_adr_id_is_an_error(self) -> None:
        shutil.copy2(self.root / "decisions/ADR-001-first.md", self.root / "decisions/ADR-001-copy.md")
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("duplicate ADR id ADR-001", result.stdout)

    def test_duplicate_machine_field_is_an_error(self) -> None:
        self.replace("decisions/ADR-001-first.md", "- Status: Implemented\n", "- Status: Implemented\n- Status: Accepted\n")
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("duplicate 'status' metadata field", result.stdout)

    def test_broken_metadata_link_is_an_error(self) -> None:
        self.replace(
            "decisions/ADR-001-first.md",
            "[fixture](ADR-002-second.md) proves the fixture status",
            "[missing](missing.md) proves the fixture status",
        )
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("broken metadata link 'missing.md'", result.stdout)

    def test_missing_relation_target_is_an_error(self) -> None:
        self.replace("decisions/ADR-004-new.md", "- Supersedes: ADR-003", "- Supersedes: ADR-099")
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("Supersedes target ADR-099 does not exist", result.stdout)

    def test_one_sided_supersede_source_is_an_error(self) -> None:
        self.replace("decisions/ADR-004-new.md", "- Supersedes: ADR-003\n", "")
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("one-sided supersede link: ADR-003 Superseded-by ADR-004", result.stdout)

    def test_one_sided_supersede_target_is_an_error(self) -> None:
        self.replace("decisions/ADR-003-old.md", "- Superseded-by: ADR-004\n", "")
        self.replace("decisions/ADR-003-old.md", "- Status: Superseded", "- Status: Accepted")
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("one-sided supersede link: ADR-004 Supersedes ADR-003", result.stdout)

    def test_superseded_status_without_link_is_a_mismatch(self) -> None:
        self.replace("decisions/ADR-003-old.md", "- Superseded-by: ADR-004\n", "")
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("Status is Superseded but Superseded-by is missing", result.stdout)

    def test_superseded_by_on_non_superseded_adr_is_a_mismatch(self) -> None:
        self.replace("decisions/ADR-004-new.md", "- Status: Accepted", "- Status: Implemented")
        self.replace("decisions/ADR-003-old.md", "- Superseded-by: ADR-004", "- Superseded-by: ADR-002")
        self.replace("decisions/ADR-003-old.md", "- Status: Superseded", "- Status: Accepted")
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("Superseded-by is set but Status is Accepted", result.stdout)

    def test_superseded_target_must_have_superseded_status(self) -> None:
        self.replace("decisions/ADR-003-old.md", "- Status: Superseded", "- Status: Implemented")
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("status/text mismatch: ADR-003 is superseded by ADR-004", result.stdout)

    def test_amend_of_superseded_adr_is_an_error(self) -> None:
        self.replace("decisions/ADR-002-second.md", "- Amends: ADR-001", "- Amends: ADR-003")
        self.regenerate()
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("ADR-002 Amends ADR-003 whose Status is Superseded", result.stdout)

    def test_self_relation_is_an_error(self) -> None:
        self.replace("decisions/ADR-002-second.md", "- Amends: ADR-001", "- Amends: ADR-002")
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("amends cannot name the ADR itself", result.stdout)

    def test_supersede_or_amend_cycle_is_an_error(self) -> None:
        self.replace("decisions/ADR-001-first.md", "- Issues: #12, #34\n", "- Issues: #12, #34\n- Amends: ADR-002\n")
        self.regenerate()
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("supersede/amend cycle: ADR-001 -> ADR-002 -> ADR-001", result.stdout)

    def test_stale_generated_index_is_an_error(self) -> None:
        self.replace("decisions/ADR-001-first.md", "- Status: Implemented", "- Status: Accepted")
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("decisions/README.md is stale", result.stdout)

    def test_missing_generated_markers_are_an_error(self) -> None:
        self.replace(README, "<!-- generated:adr-graph:end -->\n", "")
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("generated block markers not found", result.stdout)

    def test_missing_area_register_is_an_error(self) -> None:
        (self.root / "decisions/registers/rendering.md").unlink()
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("decisions/registers/rendering.md is missing", result.stdout)

    def test_stale_register_decision_list_is_an_error(self) -> None:
        self.replace(
            "decisions/ADR-001-first.md",
            "# ADR-001: First fixture decision",
            "# ADR-001: Renamed fixture decision",
        )
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("decisions/registers/rendering.md is stale", result.stdout)

    def test_generator_write_updates_index_and_graph(self) -> None:
        self.replace("decisions/ADR-001-first.md", "# ADR-001: First fixture decision", "# ADR-001: Updated fixture decision")
        self.assertEqual(self.run_gen("--check").returncode, 1)
        result = self.run_gen("--write")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("| [ADR-001](ADR-001-first.md) | Updated fixture decision | Implemented | rendering |", self.read(README))
        self.assertIn(
            "- [ADR-001](../ADR-001-first.md) — Updated fixture decision — **Implemented**",
            self.read("decisions/registers/rendering.md"),
        )
        self.assertEqual(self.run_check().returncode, 0, self.run_check().stdout)

    def test_generator_check_does_not_write(self) -> None:
        self.replace("decisions/ADR-001-first.md", "- Status: Implemented", "- Status: Accepted")
        before = self.read(README)
        result = self.run_gen("--check")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertEqual(before, self.read(README))

    def test_legacy_status_line_in_body_is_an_error(self) -> None:
        self.replace(
            "decisions/ADR-001-first.md",
            "## Context\n",
            "- Status: Proposed\n\n## Context\n",
        )
        # The duplicate header field is caught by the parser; a legacy line after the first ## is
        # not part of the metadata block, and the metadata itself would still drive the index.
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("duplicate 'status' metadata field", result.stdout)

    def test_missing_decisions_directory_is_a_usage_error(self) -> None:
        empty = Path(self._temp.name) / "empty"
        empty.mkdir()
        result = subprocess.run(
            [sys.executable, "-B", str(CHECK), "--repo-root", str(empty)],
            capture_output=True,
            text=True,
            encoding="utf-8",
        )
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()

#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Self-tests for scripts/check_action_pins.py (the action-pin gate).

    python -B -m unittest discover -s scripts/tests -p "test_*.py" -v

Each test builds a throwaway repository with its own `.github/` tree:

* a tag-pinned action (`@v4`) is a finding,
* a full 40-hex SHA (with or without a trailing version comment) passes,
* a local `./` action is not checked,
* the scan covers `.github/actions/*/action.yml` as well as the workflows,
* exit 2 when there is no `.github/workflows` directory,
* the JSON report names the gate and every finding.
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
GATE = SCRIPTS_DIR / "check_action_pins.py"

SHA = "8ade135a41bc03ea155e62e844d188df1ea18608"


class ActionPinGateTests(unittest.TestCase):
    def setUp(self) -> None:
        self._temp = tempfile.TemporaryDirectory()
        self.repo = Path(self._temp.name)
        (self.repo / "scripts").mkdir()
        (self.repo / ".github" / "workflows").mkdir(parents=True)
        shutil.copy2(GATE, self.repo / "scripts" / GATE.name)

    def tearDown(self) -> None:
        self._temp.cleanup()

    def write(self, rel: str, text: str) -> None:
        path = self.repo / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def run_gate(self, *extra: str) -> subprocess.CompletedProcess:
        return subprocess.run(
            [sys.executable, "-B", str(self.repo / "scripts" / GATE.name), *extra],
            capture_output=True,
            text=True,
            encoding="utf-8",
        )

    def test_tag_pinned_action_is_a_finding(self) -> None:
        self.write(
            ".github/workflows/ci.yml",
            "jobs:\n  b:\n    steps:\n      - uses: actions/checkout@v4\n",
        )
        result = self.run_gate()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("actions/checkout@v4", result.stdout)
        self.assertIn("ci.yml:4", result.stdout)

    def test_sha_pinned_action_passes(self) -> None:
        self.write(
            ".github/workflows/ci.yml",
            "jobs:\n  b:\n    steps:\n"
            "      - uses: actions/checkout@{sha} # v4.1.1\n"
            "        with:\n          fetch-depth: 2\n".format(sha=SHA),
        )
        result = self.run_gate()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("every remote action is SHA-pinned", result.stdout)

    def test_local_action_is_not_checked(self) -> None:
        self.write(
            ".github/workflows/ci.yml",
            "jobs:\n  b:\n    steps:\n      - uses: ./.github/actions/ccache\n",
        )
        result = self.run_gate()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_composite_action_file_is_scanned(self) -> None:
        self.write(
            ".github/actions/thing/action.yml",
            "runs:\n  using: composite\n  steps:\n      - uses: actions/cache@v4\n",
        )
        result = self.run_gate()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn(".github/actions/thing/action.yml", result.stdout)

    def test_short_sha_is_a_finding(self) -> None:
        self.write(
            ".github/workflows/ci.yml",
            "jobs:\n  b:\n    steps:\n      - uses: actions/checkout@8ade135\n",
        )
        result = self.run_gate()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("8ade135", result.stdout)

    def test_missing_workflows_dir_is_a_usage_error(self) -> None:
        shutil.rmtree(self.repo / ".github" / "workflows")
        result = self.run_gate()
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)

    def test_json_report(self) -> None:
        self.write(
            ".github/workflows/ci.yml",
            "jobs:\n  b:\n    steps:\n      - uses: actions/checkout@v4\n",
        )
        result = self.run_gate("--json")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        payload = json.loads(result.stdout)
        self.assertFalse(payload["ok"])
        self.assertEqual(payload["gate"], "action-pins")
        self.assertEqual(len(payload["findings"]), 1)
        self.assertEqual(payload["findings"][0]["value"], "actions/checkout@v4")
        self.assertEqual(payload["exit_code"], 1)


if __name__ == "__main__":
    unittest.main()

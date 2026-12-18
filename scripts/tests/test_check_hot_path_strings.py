#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Self-tests for scripts/check_hot_path_strings.py (ADR-086 slice 86c ratchet).

    python -B -m unittest discover -s scripts/tests -p "test_*.py" -v

Each test builds a throwaway repository tree with a hot-path source file and mutates one thing:
the token scan finds the three rule kinds (and ignores comments and string literals), a new
violation is an error, an allowlisted count is a ratchet that only shrinks, --update lowers but
refuses to raise, and a stale or missing allowlist entry is reported.
"""

from __future__ import annotations

import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TESTS_DIR = Path(__file__).resolve().parent
SCRIPTS_DIR = TESTS_DIR.parent
GATE = SCRIPTS_DIR / "check_hot_path_strings.py"


class HotPathStringsGateTests(unittest.TestCase):
    def setUp(self) -> None:
        self._temp = tempfile.TemporaryDirectory()
        self.repo = Path(self._temp.name)
        (self.repo / "scripts").mkdir()
        shutil.copy2(GATE, self.repo / "scripts" / GATE.name)
        (self.repo / "src" / "ui" / "paint").mkdir(parents=True)
        self.source = self.repo / "src" / "ui" / "paint" / "sample.cpp"

    def tearDown(self) -> None:
        self._temp.cleanup()

    def write_source(self, text: str) -> None:
        self.source.write_text(text, encoding="utf-8")

    def run_gate(self, *args: str) -> subprocess.CompletedProcess:
        return subprocess.run(
            [sys.executable, "-B", str(self.repo / "scripts" / GATE.name), *args],
            cwd=str(self.repo),
            capture_output=True,
            text=True,
            encoding="utf-8",
        )

    def test_clean_source_passes(self) -> None:
        self.write_source(
            "// parse_color(value) in a comment is not a violation\n"
            "const char* text = \"parse_color == \\\"x\\\" std::string(text)\";\n"
            "int width(const View& value) { return value.width; }\n"
        )
        result = self.run_gate()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("0 error(s)", result.stdout)

    def test_new_violation_is_an_error(self) -> None:
        self.write_source("int f(std::string_view text) { return parse_px(text); }\n")
        result = self.run_gate()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("ERROR src/ui/paint/sample.cpp parse", result.stdout)
        self.assertIn("not in the allowlist", result.stdout)

    def test_all_three_rules_are_seen(self) -> None:
        self.write_source(
            "void f(std::string_view text) {\n"
            "  (void)parse_color(text);\n"
            "  std::string copy(text);\n"
            "  std::string direct = std::string(text);\n"
            "  bool equal = text == \"red\";\n"
            "  bool found = text.find(\"blue\") != std::string_view::npos;\n"
            "}\n"
        )
        self.assertEqual(self.run_gate("--update").returncode, 0)
        baseline = (self.repo / "scripts" / "hot-path-strings-allowlist.txt").read_text()
        self.assertIn("src/ui/paint/sample.cpp parse 1", baseline)
        self.assertIn("src/ui/paint/sample.cpp std-string-view 2", baseline)
        self.assertIn("src/ui/paint/sample.cpp literal-compare 2", baseline)
        result = self.run_gate()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_allowlisted_count_may_not_grow(self) -> None:
        self.write_source("int f(std::string_view text) { return parse_px(text); }\n")
        self.assertEqual(self.run_gate("--update").returncode, 0)
        self.write_source(
            "int f(std::string_view text) { return parse_px(text) + parse_length(text); }\n"
        )
        result = self.run_gate()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("ERROR src/ui/paint/sample.cpp parse", result.stdout)
        self.assertIn("exceeds the allowlisted 1", result.stdout)

    def test_update_refuses_to_raise(self) -> None:
        self.write_source("int f(std::string_view text) { return parse_px(text); }\n")
        self.assertEqual(self.run_gate("--update").returncode, 0)
        self.write_source(
            "int f(std::string_view text) { return parse_px(text) + parse_length(text); }\n"
        )
        result = self.run_gate("--update")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("instead of raising the allowlist", result.stderr)
        baseline = (self.repo / "scripts" / "hot-path-strings-allowlist.txt").read_text()
        self.assertIn("src/ui/paint/sample.cpp parse 1", baseline)

    def test_shrinking_warns_and_update_tightens(self) -> None:
        self.write_source(
            "int f(std::string_view text) { return parse_px(text) + parse_length(text); }\n"
        )
        self.assertEqual(self.run_gate("--update").returncode, 0)
        self.write_source("int f(std::string_view text) { return parse_px(text); }\n")
        result = self.run_gate()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("WARN src/ui/paint/sample.cpp parse", result.stdout)
        self.assertIn("tighten it with --update", result.stdout)
        self.assertEqual(self.run_gate("--update").returncode, 0)
        baseline = (self.repo / "scripts" / "hot-path-strings-allowlist.txt").read_text()
        self.assertIn("src/ui/paint/sample.cpp parse 1", baseline)

    def test_missing_baselined_file_errors(self) -> None:
        self.write_source("int f(std::string_view text) { return parse_px(text); }\n")
        self.assertEqual(self.run_gate("--update").returncode, 0)
        self.source.unlink()
        result = self.run_gate()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("names a file that does not exist", result.stdout)


if __name__ == "__main__":
    unittest.main()

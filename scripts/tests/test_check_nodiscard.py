#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Self-tests for scripts/check_nodiscard.py (the [[nodiscard]] gate of ADR-127).

    python -B -m unittest discover -s scripts/tests -p "test_*.py" -v
"""

from __future__ import annotations

import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

GATE = Path(__file__).resolve().parent.parent / "check_nodiscard.py"


class NodiscardGateTests(unittest.TestCase):
    def setUp(self) -> None:
        self._temp = tempfile.TemporaryDirectory()
        self.repo = Path(self._temp.name)
        (self.repo / "scripts").mkdir()
        shutil.copy2(GATE, self.repo / "scripts" / GATE.name)
        (self.repo / "include").mkdir()

    def tearDown(self) -> None:
        self._temp.cleanup()

    def run_gate(self, header: str):
        (self.repo / "include" / "api.hpp").write_text(header, encoding="utf-8")
        return subprocess.run(
            [sys.executable, "-B", str(self.repo / "scripts" / GATE.name)],
            capture_output=True,
            text=True,
            cwd=self.repo,
        )

    def test_unmarked_expected_is_an_error(self) -> None:
        result = self.run_gate("struct A {\n    std::expected<void, int> run();\n};\n")
        self.assertEqual(result.returncode, 1)
        self.assertIn("include/api.hpp:2", result.stdout)

    def test_marked_on_the_same_line_passes(self) -> None:
        result = self.run_gate("struct A {\n    [[nodiscard]] std::expected<void, int> run();\n};\n")
        self.assertEqual(result.returncode, 0, result.stdout)

    def test_virtual_with_the_attribute_first_passes(self) -> None:
        result = self.run_gate("struct A {\n    [[nodiscard]] virtual std::expected<int, int> run() = 0;\n};\n")
        self.assertEqual(result.returncode, 0, result.stdout)

    def test_attribute_on_the_previous_line_passes(self) -> None:
        result = self.run_gate("struct A {\n    [[nodiscard]]\n    std::expected<int, int> run();\n};\n")
        self.assertEqual(result.returncode, 0, result.stdout)

    def test_await_resume_is_exempt(self) -> None:
        result = self.run_gate("struct A {\n    std::expected<int, int> await_resume() { return {}; }\n};\n")
        self.assertEqual(result.returncode, 0, result.stdout)

    def test_a_type_alias_and_a_local_are_not_declarations(self) -> None:
        header = "using R = std::expected<int, int>;\n// std::expected<int, int> note(\n"
        result = self.run_gate(header)
        self.assertEqual(result.returncode, 0, result.stdout)

    def test_the_repository_itself_is_clean(self) -> None:
        real = Path(__file__).resolve().parent.parent.parent
        result = subprocess.run([sys.executable, "-B", str(GATE)], capture_output=True, text=True, cwd=real)
        self.assertEqual(result.returncode, 0, result.stdout)


if __name__ == "__main__":
    unittest.main()

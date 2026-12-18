#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Unit tests for scripts/notes_stage_split.py output parsing and table formatting."""

from __future__ import annotations

import importlib.util
import unittest
from pathlib import Path

SCRIPTS_DIR = Path(__file__).resolve().parent.parent
SCRIPT = SCRIPTS_DIR / "notes_stage_split.py"

SAMPLE = """\
off      cursor gpu_p50=1.250 gpu_p95=2.500 cpu_p50=4.500 presented=120/120 target=0 partial=0 damage_copies=0 retention=0 full_repaints=120
off      cursor stage_p50_ms style=1.000 layout=2.000 paint=0.500 record=0.250 submit=0.125 stage_p95_ms style=1.100 layout=2.200 paint=0.600 record=0.300 submit=0.150
"""


class NotesStageSplitTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        spec = importlib.util.spec_from_file_location("notes_stage_split", SCRIPT)
        cls.module = importlib.util.module_from_spec(spec)
        assert spec.loader is not None
        spec.loader.exec_module(cls.module)

    def test_parse_output(self) -> None:
        record = self.module.parse_output(SAMPLE)
        self.assertEqual(record["mode"], "off")
        self.assertEqual(record["scene"], "cursor")
        self.assertEqual(record["presented"], 120)
        self.assertAlmostEqual(record["cpu_p50"], 4.5)
        self.assertAlmostEqual(record["style_p50"], 1.0)
        self.assertAlmostEqual(record["submit_p95"], 0.15)

    def test_missing_stage_line_is_refused(self) -> None:
        with self.assertRaises(ValueError):
            self.module.parse_output(
                "off cursor gpu_p50=1.250 gpu_p95=2.500 cpu_p50=4.500 presented=120/120\n"
            )


if __name__ == "__main__":
    unittest.main()

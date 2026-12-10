#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Fixture tests for scripts/check_hook_cost.py (the hook cost ledger gate, issue #1559).

    python -B -m unittest discover -s scripts/tests -p "test_check_hook_cost.py" -v
"""

from __future__ import annotations

import copy
import sys
import unittest
from pathlib import Path

SCRIPTS_DIR = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(SCRIPTS_DIR))

import check_hook_cost as gate  # noqa: E402


class CoverageTests(unittest.TestCase):
    def setUp(self) -> None:
        self.ledger = gate.load_ledger()

    def test_the_committed_ledger_covers_every_hook(self) -> None:
        self.assertEqual(gate.coverage(self.ledger), [])

    def test_the_required_set_has_the_core_and_the_manifest_hooks(self) -> None:
        core = gate.core_hooks()
        self.assertIn("useState", core)
        self.assertIn("useLayoutEffect", core)
        self.assertIn("useFocusTrap", gate.manifest_hooks())

    def test_a_hook_without_a_row_is_reported(self) -> None:
        ledger = copy.deepcopy(self.ledger)
        del ledger["hooks"]["useRef"]
        errors = gate.coverage(ledger)
        self.assertTrue(any(error.startswith("useRef: no ledger row") for error in errors), errors)

    def test_an_unmeasured_row_needs_a_reason(self) -> None:
        ledger = copy.deepcopy(self.ledger)
        ledger["hooks"]["useEffect"] = {"status": "unmeasured", "reason": " "}
        errors = gate.coverage(ledger)
        self.assertTrue(any("unmeasured with no reason" in error for error in errors), errors)

    def test_a_measured_row_must_name_a_known_probe_with_a_fixture(self) -> None:
        ledger = copy.deepcopy(self.ledger)
        ledger["hooks"]["useRef"] = {"status": "measured", "probes": ["NoSuchProbe"]}
        errors = gate.coverage(ledger)
        self.assertTrue(any("NoSuchProbe is not in the ledger" in error for error in errors), errors)
        self.assertTrue(any("NoSuchProbe.tsx is missing" in error for error in errors), errors)


class CompareTests(unittest.TestCase):
    def setUp(self) -> None:
        self.ledger = gate.load_ledger()
        self.rows = {gate.BASELINE: dict(self.ledger["baseline"])}
        for name, entry in self.ledger["probes"].items():
            self.rows[name] = {"bytes": entry["bytes"], "allocs": entry["allocs"]}

    def test_a_matching_measurement_passes(self) -> None:
        self.assertEqual(gate.compare(self.ledger, self.rows), [])

    def test_a_hook_that_grows_fails(self) -> None:
        self.rows["Ref"]["bytes"] += 8
        errors = gate.compare(self.ledger, self.rows)
        self.assertEqual(len(errors), 1)
        self.assertIn("grew", errors[0])

    def test_a_hook_that_shrinks_leaves_a_stale_pin(self) -> None:
        self.rows["Animated"]["allocs"] -= 1
        errors = gate.compare(self.ledger, self.rows)
        self.assertEqual(len(errors), 1)
        self.assertIn("stale", errors[0])

    def test_a_new_probe_needs_a_declared_cost(self) -> None:
        self.rows["Brand"] = {"bytes": 8, "allocs": 0}
        errors = gate.compare(self.ledger, self.rows)
        self.assertTrue(any("has no ledger row" in error for error in errors), errors)

    def test_the_baseline_is_pinned_too(self) -> None:
        self.rows[gate.BASELINE]["bytes"] += 8
        self.assertTrue(gate.compare(self.ledger, self.rows))

    def test_measured_subtracts_the_baseline(self) -> None:
        values = {"Plain_sizeof": 100, "Plain_allocs": 5, "X_sizeof": 164, "X_allocs": 4}
        rows = gate.measured(values)
        self.assertEqual(rows["X"], {"bytes": 64, "allocs": -1})


if __name__ == "__main__":
    unittest.main()

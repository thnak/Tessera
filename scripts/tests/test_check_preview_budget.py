#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""CLI self-tests for scripts/check_preview_budget.py (the P6 two-sided ratchet, issue #170; #395).

    python -B -m unittest discover -s scripts/tests -p "test_*.py" -v

Every test builds a throwaway tree with fake modules, a fake sample and a fake `node` that prints a
probe report, then runs the real CLI, so the cases are about what a user sees -- the exit code, the
words on stdout/stderr, and whether the budget file changed -- rather than about internals. The fake
node returns fixed raw samples and a fixed calibration, so the normalized latency the gate computes is
deterministic and no test needs a real Node or an Emscripten build.

The cases are exactly the behaviours a two-sided ratchet buys, plus the ones that keep it honest:

* worse than the budget by more than `tolerance.worse` -> exit 1 (the regression side),
* much better -> exit 1 telling you to tighten (the staleness side; without it the budget rots),
* inside each side's band -> exit 0,
* `--update` re-pins a tightening but refuses to loosen, and writes nothing when it refuses,
* a `warn` entry reports the same regression as a warning, not an error,
* two runs of the same tree must agree,
* a malformed budget, an unknown status or a missing module is not a pass,
* the calibration contract is enforced: a budget without a reference calibration, and a probe whose
  calibration workload changed or collapsed, are setup errors rather than silent re-baselines,
* the reported latency is normalized by `reference_ms / calibration_ms`.

The pure band arithmetic is covered in `test_preview_budget_ratchet.py`.
"""

from __future__ import annotations

import json
import os
import shutil
import stat
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TESTS_DIR = Path(__file__).resolve().parent
SCRIPTS_DIR = TESTS_DIR.parent
GATE = SCRIPTS_DIR / "check_preview_budget.py"
MEASURE = SCRIPTS_DIR / "preview_budget_measure.py"
RATCHET = SCRIPTS_DIR / "preview_budget_ratchet.py"

sys.path.insert(0, str(SCRIPTS_DIR))
import preview_budget_measure as measure  # noqa: E402  (sibling script, stdlib only)

# The fake probe's fixed samples. The calibration equals the reference, so a default run normalizes
# each raw figure to itself; a test that wants a different divisor sets TESSERA_FAKE_CALIBRATION.
CALIBRATION_MS = 15.0
COLD_RAW_MS = 10.0
EDIT_SAMPLE_MS = 0.02
EDIT_SAMPLES_RAW = (0.03, EDIT_SAMPLE_MS)

# The reference calibration a test budget records. The value is arbitrary -- it is a divisor, not a
# measurement -- but it must be present and positive, because the latency rows are normalized by it.
TEST_REFERENCE_MS = 15.0


def fake_node_source() -> str:
    """A stand-in for `node`: it answers the probe's two modes with fixed, deterministic numbers."""
    return """#!{python}
import json
import os
import sys

calibration = float(os.environ.get("TESSERA_FAKE_CALIBRATION", "{calibration}"))
mode = sys.argv[4] if len(sys.argv) > 4 else "--cold"
report = {{
    "calibration_ms": calibration,
    "calibration_checksum": int(os.environ.get("TESSERA_FAKE_CHECKSUM", "40185732")),
    "calibration_iterations": int(os.environ.get("TESSERA_FAKE_ITERATIONS", "4000000")),
    "cold_engine_ready_raw_ms": {cold},
    "samples": {samples} if mode == "--edits" else [],
}}
print(json.dumps(report))
""".format(
        python=sys.executable,
        calibration=CALIBRATION_MS,
        cold=COLD_RAW_MS,
        samples=json.dumps(list(EDIT_SAMPLES_RAW)),
    )


class PreviewBudgetGateTests(unittest.TestCase):
    def setUp(self) -> None:
        self._temp = tempfile.TemporaryDirectory()
        self.repo = Path(self._temp.name)
        scripts = self.repo / "scripts"
        (scripts / "ci").mkdir(parents=True)
        shutil.copy2(GATE, scripts / GATE.name)
        shutil.copy2(MEASURE, scripts / MEASURE.name)
        shutil.copy2(RATCHET, scripts / RATCHET.name)
        # The fake node never reads the probe, but the path has to exist because the measurement
        # module requires it before it runs a probe.
        (scripts / "ci" / "preview_budget_probe.mjs").write_text("// stub\n", encoding="utf-8")

        sample = self.repo / "samples" / "parity-demo" / "Counter.tsx"
        sample.parent.mkdir(parents=True)
        sample.write_text("export function Counter() { return null; }\n", encoding="utf-8")

        # Every module the studio loads: the probe only needs the first loader, but a complete site is
        # what the default module-dir lookup requires.
        self.module_dir = self.repo / "build" / "pages"
        self.module_dir.mkdir(parents=True)
        for name in measure.MODULE_FILES:
            (self.module_dir / name).write_bytes(b"module")

        self.node = self.repo / "fake_node"
        self.node.write_text(fake_node_source(), encoding="utf-8")
        self.node.chmod(self.node.stat().st_mode | stat.S_IXUSR)

        self.budget = self.repo / "tests" / "golden" / "perf" / "preview_budget.json"
        self.budget.parent.mkdir(parents=True)
        self.cold = round(COLD_RAW_MS * TEST_REFERENCE_MS / CALIBRATION_MS, 3)
        self.edit = round(EDIT_SAMPLE_MS * TEST_REFERENCE_MS / CALIBRATION_MS, 3)
        self.write_budget()

    def tearDown(self) -> None:
        self._temp.cleanup()

    def write_budget(
        self,
        cold: float | None = None,
        edit: float | None = None,
        cold_status: str = "enforce",
        edit_status: str = "enforce",
        tolerance: float = 5.0,
        reference_ms: float | None = TEST_REFERENCE_MS,
    ) -> None:
        measurement = {
            "cold_runs": 5,
            "edit_probe_runs": 5,
            "edit_samples_per_run": 30,
            "edit_warmup": 5,
            "statistic": "min",
            "normalization": "measured_ms * calibration_reference_ms / calibration_ms",
        }
        if reference_ms is not None:
            measurement["calibration_reference_ms"] = reference_ms
        document = {
            "schema": 1,
            "measurement": measurement,
            "tolerance": {
                "default": {"better": 20.0, "worse": 300.0},
                "cold_engine_ready_ms": {"better": 1.0, "worse": tolerance},
                "edit_compile_ms": {"better": 1.0, "worse": tolerance},
            },
            "entries": {
                "cold_engine_ready_ms": {
                    "budget": self.cold if cold is None else cold,
                    "status": cold_status,
                    "unit": "ms",
                    "measures": "the engine's share of cold time-to-first-frame",
                },
                "edit_compile_ms": {
                    "budget": self.edit if edit is None else edit,
                    "status": edit_status,
                    "unit": "ms",
                    "measures": "the engine's share of edit-to-view",
                },
            },
        }
        self.budget.write_text(json.dumps(document, indent=2) + "\n", encoding="utf-8")

    def read_budget(self) -> dict:
        return json.loads(self.budget.read_text(encoding="utf-8"))

    def run_gate(
        self, *args: str, module_dir: bool = True, env: dict | None = None
    ) -> subprocess.CompletedProcess:
        command = [
            sys.executable,
            "-B",
            str(self.repo / "scripts" / GATE.name),
            "--node",
            str(self.node),
            "--budget",
            str(self.budget),
        ]
        if module_dir:
            command.extend(["--module-dir", str(self.module_dir)])
        command.extend(args)
        return subprocess.run(
            command,
            cwd=str(self.repo),
            capture_output=True,
            text=True,
            encoding="utf-8",
            env=dict(os.environ, **(env or {})),
        )

    # --- the ratchet, both sides ---------------------------------------------------------------

    def test_matching_budget_passes(self) -> None:
        result = self.run_gate("--check")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("0 error(s)", result.stdout)

    def test_worse_than_the_budget_fails(self) -> None:
        # 10% below the measurement, so the measured value sits outside the 5% band on the high side.
        self.write_budget(cold=self.cold * 0.9)
        result = self.run_gate("--check")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("ERROR cold_engine_ready_ms", result.stdout)
        self.assertIn("upper bound", result.stdout)

    def test_much_better_than_the_budget_fails_as_stale(self) -> None:
        # Twice the measured value: far outside a 5% band, so the budget is stale, not fine.
        self.write_budget(cold=self.cold * 2)
        result = self.run_gate("--check")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("ERROR cold_engine_ready_ms", result.stdout)
        self.assertIn("tighten it with --update", result.stdout)

    def test_inside_the_tolerance_passes_both_ways(self) -> None:
        # The fixture's entries allow +5% (worse) and -1% (better), so 2% either way is a pass and
        # both sides are exercised inside their own band rather than one shared one.
        self.write_budget(cold=self.cold / 1.02)  # measured ~2% over budget
        self.assertEqual(self.run_gate("--check").returncode, 0)
        self.write_budget(cold=self.cold / 0.995)  # measured ~0.5% under budget
        self.assertEqual(self.run_gate("--check").returncode, 0)

    def test_a_small_improvement_beyond_the_better_band_is_already_stale(self) -> None:
        # The better-side band is deliberately tight (1%): "4% faster" is real news and the budget
        # must not silently keep 4% of slack.
        self.write_budget(cold=self.cold / 0.96)
        result = self.run_gate("--check")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("tighten it with --update", result.stdout)

    # --- --update ------------------------------------------------------------------------------

    def test_update_tightens_a_stale_budget(self) -> None:
        self.write_budget(cold=self.cold * 2)
        result = self.run_gate("--update")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(
            self.read_budget()["entries"]["cold_engine_ready_ms"]["budget"], self.cold
        )

    def test_update_refuses_to_loosen_and_writes_nothing(self) -> None:
        self.write_budget(cold=self.cold * 0.9)
        before = self.budget.read_text(encoding="utf-8")
        result = self.run_gate("--update")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("refuses to loosen", result.stderr)
        self.assertEqual(self.budget.read_text(encoding="utf-8"), before)

    def test_update_also_refuses_to_loosen_a_warned_entry(self) -> None:
        # Warning is about the *gate*, not about the ratchet: a warned row re-pinned on a loaded
        # machine would bake machine load in as headroom, so the refusal is uniform. The checked-in
        # budget's own history is the evidence: an --update on a busy box moved the cold row from
        # 16.4 ms to 23.6 ms with no code change at all.
        self.write_budget(edit=self.edit * 0.9, edit_status="warn")
        before = self.budget.read_text(encoding="utf-8")
        result = self.run_gate("--update")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("refuses to loosen", result.stderr)
        self.assertEqual(self.budget.read_text(encoding="utf-8"), before)

    def test_update_refreshes_the_measurement_counts(self) -> None:
        self.write_budget(cold=self.cold * 2)
        result = self.run_gate("--update")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        measurement = self.read_budget()["measurement"]
        self.assertEqual(measurement["cold_runs"], 5)
        self.assertEqual(measurement["calibration_reference_ms"], TEST_REFERENCE_MS)

    # --- warn versus enforce -------------------------------------------------------------------

    def test_a_warn_entry_reports_a_regression_as_a_warning(self) -> None:
        self.write_budget(edit=self.edit * 0.9, edit_status="warn")
        result = self.run_gate("--check")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("WARN edit_compile_ms", result.stdout)
        self.assertIn("warn-only entry", result.stdout)
        self.assertNotIn("ERROR", result.stdout)

    # --- determinism and failure modes ---------------------------------------------------------

    def test_two_check_runs_agree_exactly(self) -> None:
        first = self.run_gate("--check")
        second = self.run_gate("--check")
        self.assertEqual(first.returncode, 0, first.stdout + first.stderr)
        self.assertEqual(first.stdout, second.stdout)

    def test_malformed_budget_is_a_usage_error(self) -> None:
        self.budget.write_text("{not json", encoding="utf-8")
        result = self.run_gate("--check")
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("not valid JSON", result.stderr)

    def test_unknown_status_is_a_usage_error(self) -> None:
        document = self.read_budget()
        document["entries"]["cold_engine_ready_ms"]["status"] = "advisory"
        self.budget.write_text(json.dumps(document), encoding="utf-8")
        result = self.run_gate("--check")
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("expected one of", result.stderr)

    def test_missing_module_is_a_setup_error_not_a_pass(self) -> None:
        (self.module_dir / measure.MODULE_FILES[0]).unlink()
        result = self.run_gate("--check")
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("SETUP ERROR", result.stderr)

    def test_a_partially_assembled_site_is_a_setup_error(self) -> None:
        # The default module-dir lookup requires every module the studio loads, so a site with
        # diagnostics only must report as missing rather than be accepted as a complete one.
        (self.module_dir / "tessera_canvas.wasm").unlink()
        result = self.run_gate("--check", module_dir=False)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("SETUP ERROR", result.stderr)

    def test_json_report_carries_the_measurements(self) -> None:
        result = self.run_gate("--check", "--json")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        payload = json.loads(result.stdout)
        self.assertTrue(payload["ok"])
        self.assertEqual(payload["gate"], "preview-budget")
        self.assertEqual(payload["measurements"]["cold_engine_ready_ms"], self.cold)
        self.assertEqual(payload["measurements"]["edit_compile_ms"], self.edit)

    # --- calibration normalization and its contract (#395) -------------------------------------

    def test_the_reported_latency_is_normalized_by_the_reference(self) -> None:
        # A box twice as fast as the reference (calibration 30 against a 15 ms reference) reports half
        # the normalized time, which is the whole point of the ratio.
        cold = round(COLD_RAW_MS * TEST_REFERENCE_MS / 30.0, 3)
        edit = round(EDIT_SAMPLE_MS * TEST_REFERENCE_MS / 30.0, 3)
        self.write_budget(cold=cold, edit=edit)
        result = self.run_gate("--check", "--json", env={"TESSERA_FAKE_CALIBRATION": "30"})
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        measurements = json.loads(result.stdout)["measurements"]
        self.assertEqual(measurements["cold_engine_ready_ms"], cold)
        self.assertEqual(measurements["edit_compile_ms"], edit)

    def test_a_latency_row_without_a_reference_calibration_is_a_usage_error(self) -> None:
        # The rows are normalized by it, so a budget that names a latency pin without the reference
        # it was recorded against is not a claim anyone can reproduce.
        self.write_budget(reference_ms=None)
        result = self.run_gate("--check")
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("calibration_reference_ms", result.stderr)

    def test_a_probe_with_a_different_calibration_workload_is_a_setup_error(self) -> None:
        result = self.run_gate("--check", env={"TESSERA_FAKE_ITERATIONS": "1"})
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("calibrated with 1 iterations", result.stderr)

    def test_a_probe_with_a_wrong_calibration_checksum_is_a_setup_error(self) -> None:
        result = self.run_gate("--check", env={"TESSERA_FAKE_CHECKSUM": "1"})
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("checksum", result.stderr)

    def test_a_collapsed_calibration_is_a_setup_error(self) -> None:
        result = self.run_gate("--check", env={"TESSERA_FAKE_CALIBRATION": "0"})
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("non-positive calibration", result.stderr)

    def test_no_build_validates_the_file_and_says_what_it_did_not_measure(self) -> None:
        result = self.run_gate("--check", "--no-build", module_dir=False)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("--no-build", result.stdout)
        # It must say the numbers were NOT measured here rather than print a pass that reads like
        # the budgets passed, and it must point at the lane that does measure them.
        self.assertIn("the numbers are measured by the Pages lane", result.stdout)
        self.assertIn("enforced here: cold_engine_ready_ms", result.stdout)

    def test_no_build_rejects_a_malformed_file(self) -> None:
        self.budget.write_text("{not json", encoding="utf-8")
        result = self.run_gate("--check", "--no-build", module_dir=False)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("not valid JSON", result.stderr)


if __name__ == "__main__":
    unittest.main()

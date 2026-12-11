#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Measurement half of the preview latency budget gate (issue #170, stage P6).

`check_preview_budget.py` owns the budget file and the two-sided ratchet; this module only produces
numbers, so the policy and the measurement can be read and tested apart.

**Latency is the minimum of N fresh processes, normalized to a calibration workload.** Every sample is
a separate `node` process (so JIT state and heap growth from one sample cannot leak into the next), and
the reported figure is the *smallest* of them. Contention on a shared runner can only ever *add* time
-- it cannot make a compile finish sooner than the machine allows -- so the minimum is the closest
estimate of the true cost, while a mean or a median moves with whatever else the runner is doing. This
was measured on a box that also ran a 13-test suite concurrently: one cold sample came out at 122 ms
against a 16 ms baseline, a 7.6x swing that any average would have carried into the budget.

The min alone is not enough to *enforce* (issue #395). The eight Pages-lane runs of 2026-11-16/17
measured `cold_engine_ready_ms` between 16.552 and 28.272 ms and `edit_compile_ms` between 0.083 and
0.223 ms with no relevant source change, so the CI runner alone moves the number 1.7x and 2.7x. A band
tight enough to catch a real regression would therefore fail at random. The fix is the same one the
stylesheet benchmark uses: **ratchet a number that is not machine speed**. Each process also times a
fixed, warmed integer workload, and the reported latency is

    normalized_ms = measured_ms * reference_ms / calibration_ms

where `reference_ms` is the calibration this budget was pinned with (`measurement.calibration_reference_ms`
in the budget file: a different value silently rebases every latency pin). The reference box's speed
cancels, so the row still reads in milliseconds and still means "how long this work takes on the
recorded reference profile". Measured on this box: raw `cold_engine_ready` spread 1.06x across 15 fresh
processes (1.08x with 12 CPU-burner processes on a 12-thread machine), normalized spread 1.04x -- the
calibration absorbs both CPU-speed and contention differences, because the loop and the compile run on
the same core under the same governor in the same process.

What this does **not** fix, stated so a reviewer can disagree: it assumes the ratio of integer
arithmetic speed to Wasm-compile speed is roughly constant across x86-64 runner generations, which is
plausible (both are scalar integer code) but unmeasured across hosts -- only one box was measured
here. The `worse` tolerance is set with that unmeasured component in mind, and the first Pages runs
after this lands are the real evidence. The raw wall clock is still reported every run
(`*_raw_ms`) so triage never has to guess which half moved.

**The latency rows are the engine's share only.** Cold time-to-first-frame also needs the browser's
HTML/CSS parse and, from P3, a WebGPU frame; edit-to-view also needs the same frame. Neither exists
in the Node host, so the entries are named for what they measure (`cold_engine_ready_ms`,
`edit_compile_ms`) rather than borrowing the slice's name for a number that is not that slice's
number. Adding `cold_first_frame_ms`/`edit_to_view_ms` beside them is the browser lane's job.
"""

from __future__ import annotations

import json
import os
import subprocess
from pathlib import Path
from typing import Dict, List, Optional, Sequence

SCRIPTS_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPTS_DIR.parent

SAMPLE = REPO_ROOT / "samples" / "parity-demo" / "Counter.tsx"
PROBE = SCRIPTS_DIR / "ci" / "preview_budget_probe.mjs"

# Every module the studio loads, as a pair of files next to the assembled page (issue #395).
#
# The three are lazy `import()`s from the page's own base (ADR-054 decision 3), never bundled: the
# Pages lane copies each `<name>.js` + `<name>.wasm` pair next to `index.html`. The probe times the
# first one, but a module directory is only complete when every module is present: a partially
# assembled site must report as missing rather than be timed as a complete one.
MODULES = ("tessera_diagnostics", "tessera_scene_preview", "tessera_canvas")

# The `.js` loader and the `.wasm` payload for each module, in a stable order.
MODULE_FILES = tuple(
    "{}.{}".format(module, extension) for module in MODULES for extension in ("js", "wasm")
)

# Where a built module usually is: the Pages lane's assembled site first, then a local wasm configure.
MODULE_CANDIDATES = (
    REPO_ROOT / "build" / "pages",
    REPO_ROOT / "build" / "wasm-webgpu" / "src" / "compiler" / "codegen",
)

# Repetition is part of the measurement's definition, not a tunable: a budget recorded from five
# samples is not the same claim as one recorded from fifty, so the file stores these counts.
COLD_RUNS = 5
EDIT_PROBE_RUNS = 5
EDIT_SAMPLES = 30
EDIT_WARMUP = 5
TIMEOUT_SECONDS = 300

# The probe's calibration workload, mirrored here so the gate can refuse a probe whose report carries
# a different one. The probe is the source of truth for the arithmetic; these are the contract.
#
# `reference_ms` is the calibration measured on the box the current latency pins were recorded on.
# Every pin is divided by it and multiplied by the calibration of the run being checked, so the
# reference box's own speed cancels out of the comparison. Changing it rebases every latency pin,
# which is why it lives in the budget file next to the pins rather than in code.
CALIBRATION_ITERATIONS = 4000000
CALIBRATION_CHECKSUM = 40185732

# The two measured entries whose values the gate ratchets, in report order.
LATENCY_ENTRIES = ("cold_engine_ready_ms", "edit_compile_ms")


class SetupError(Exception):
    """A required input is missing or unreadable, or a subprocess could not run."""


def require_file(path: Path, label: str) -> None:
    if not path.is_file():
        raise SetupError("{} not found: {}".format(label, path))


def default_module_dir() -> Optional[Path]:
    """The first candidate directory that holds **every** module file, or None if there is none.

    Every file, not the first module: a site assembled with diagnostics alone is exactly the state
    issue #395 exists to make impossible to pass, so a partially assembled directory must report as
    missing rather than be accepted as a complete one.
    """
    for candidate in MODULE_CANDIDATES:
        if all((candidate / name).is_file() for name in MODULE_FILES):
            return candidate
    return None


def default_node() -> str:
    """`EMSDK_NODE` first, then `node` from PATH.

    The WebGPU and Pages lanes already export `EMSDK_NODE` for the parity gates, so the probe runs on
    the same interpreter the module was tested with in CI and on whatever a developer box has.
    """
    return os.environ.get("EMSDK_NODE") or "node"


def _run_probe(node: str, module_dir: Path, mode: Sequence[str]) -> Dict:
    require_file(module_dir / MODULE_FILES[0], "Wasm module loader")
    require_file(SAMPLE, "probe source")
    require_file(PROBE, "probe script")
    command = [node, str(PROBE), str(module_dir / MODULE_FILES[0]), str(SAMPLE)]
    command.extend(mode)
    try:
        result = subprocess.run(
            command,
            cwd=str(REPO_ROOT),
            stdin=subprocess.DEVNULL,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=TIMEOUT_SECONDS,
            check=False,
        )
    except (OSError, subprocess.SubprocessError) as exc:
        raise SetupError("cannot run the preview probe: {}".format(exc)) from exc
    if result.returncode != 0:
        detail = (result.stderr or result.stdout).strip().splitlines()
        raise SetupError(
            "the preview probe failed (exit {}): {}".format(
                result.returncode, detail[0] if detail else "no diagnostics"
            )
        )
    try:
        report = json.loads(result.stdout)
    except json.JSONDecodeError as exc:
        raise SetupError("the preview probe did not print JSON: {}".format(exc)) from exc
    if not isinstance(report, dict):
        raise SetupError("the preview probe did not print a JSON object")
    return report


def calibration_from(report: Dict) -> float:
    """The calibration this probe run measured, with its contract enforced.

    A probe whose calibration is missing, zero or the wrong workload is a `SetupError`, not a
    measurement: the normalized latency multiplies by `reference_ms / calibration_ms`, so a
    calibration that silently collapsed (a JIT hoisting the loop, an edit that changed the iteration
    count) would inflate every latency into a false regression, and one that silently changed would
    make the ratio meaningless. The checksum is what makes "it ran in full" checkable rather than
    assumed.
    """
    iterations = report.get("calibration_iterations")
    if iterations != CALIBRATION_ITERATIONS:
        raise SetupError(
            "the preview probe calibrated with {} iterations, expected {}: the measurement's "
            "definition changed, so every latency pin is stale".format(
                iterations, CALIBRATION_ITERATIONS
            )
        )
    checksum = report.get("calibration_checksum")
    if checksum != CALIBRATION_CHECKSUM:
        raise SetupError(
            "the preview probe's calibration checksum is {!r}, expected {}: the workload did not "
            "run as recorded, so the normalized latency would be meaningless".format(
                checksum, CALIBRATION_CHECKSUM
            )
        )
    value = report.get("calibration_ms")
    if not isinstance(value, (int, float)) or isinstance(value, bool) or value <= 0:
        raise SetupError(
            "the preview probe's calibration_ms is {!r}; a non-positive calibration cannot normalize "
            "a latency".format(value)
        )
    return float(value)


def latency_measurements(
    node: str, module_dir: Path, reference_ms: float
) -> Dict[str, float]:
    """The two latency rows plus their raw and calibration companions.

    Each row is `min(measured * reference_ms / calibration)` over fresh processes, in that process's
    own units: multiplying by `reference_ms` and dividing by the process's calibration converts "how
    long this took on this box while it ran" into "how long it takes on the recorded reference
    profile". The minimum is taken *after* normalizing, because what is being minimized is the work,
    not the box: a process that was descheduled has both a larger latency and a larger calibration,
    so the ratio is already mostly immune, and taking the minimum of the ratio picks the cleanest run.

    A minimum, not an average, for the reason in the module docstring: contention only adds time, so
    the smallest sample is the best estimate of the true cost.

    `*_raw_ms` is reported unnormalized, and is not gated: it is the number a human reads to tell
    "the code got slower" from "the box got slower", which is otherwise indistinguishable in the
    normalized row alone.
    """
    cold_raw: List[float] = []
    cold_normalized: List[float] = []
    calibrations: List[float] = []
    for _ in range(COLD_RUNS):
        report = _run_probe(node, module_dir, ("--cold",))
        calibration = calibration_from(report)
        calibrations.append(calibration)
        raw = float(report["cold_engine_ready_raw_ms"])
        cold_raw.append(raw)
        cold_normalized.append(raw * reference_ms / calibration)

    edits_raw: List[float] = []
    edits_normalized: List[float] = []
    for _ in range(EDIT_PROBE_RUNS):
        report = _run_probe(
            node,
            module_dir,
            ("--edits", str(EDIT_SAMPLES), "--warmup", str(EDIT_WARMUP)),
        )
        calibration = calibration_from(report)
        calibrations.append(calibration)
        samples = [float(value) for value in report["samples"]]
        if not samples:
            raise SetupError("the preview probe returned no edit samples")
        # The per-edit minimum *within* a probe is the floor of a single edit; the minimum across
        # probes then picks the quietest process. Both steps remove contention, never the code's cost.
        raw = min(samples)
        edits_raw.append(raw)
        edits_normalized.append(raw * reference_ms / calibration)

    return {
        "cold_engine_ready_ms": round(min(cold_normalized), 3),
        "edit_compile_ms": round(min(edits_normalized), 3),
        # Unnormalized companions, reported but never gated: a human reads these to tell "the code
        # got slower" from "the box got slower", which the normalized row alone cannot distinguish.
        "cold_engine_ready_raw_ms": round(min(cold_raw), 3),
        "edit_compile_raw_ms": round(min(edits_raw), 3),
        # The box's own speed, on the same workload the pins were recorded against. Above the
        # reference means this box is faster than the one the pins came from, and the normalized row
        # is scaled up accordingly; the ratio of the two is the whole normalization, printed so it is
        # auditable from a CI log without re-running anything.
        "calibration_ms": round(min(calibrations), 3),
        "calibration_reference_ms": round(reference_ms, 3),
    }


def measure(module_dir: Path, node: str, reference_ms: float) -> Dict[str, float]:
    """Every measured row: the two latency rows and their companions."""
    return latency_measurements(node, module_dir, reference_ms)


def measurement_counts(reference_ms: float) -> Dict[str, object]:
    """The sample counts and the calibration the rows were recorded with.

    Stored in the budget file, because a budget recorded from five normalized samples on a reference
    calibration is not the same claim as one recorded from fifty against a different reference.
    """
    return {
        "cold_runs": COLD_RUNS,
        "edit_probe_runs": EDIT_PROBE_RUNS,
        "edit_samples_per_run": EDIT_SAMPLES,
        "edit_warmup": EDIT_WARMUP,
        # The statistic is part of the claim: a budget recorded as a minimum is not the same claim as
        # one recorded as a mean, so the file records which it is.
        "statistic": "min",
        # How a wall-clock number became a portable one (issue #395). `reference_ms` is the divisor
        # the pins were recorded against; `iterations` and `checksum` pin the workload itself, so a
        # probe that quietly stopped doing the same work is a setup error rather than a new baseline.
        "normalization": "measured_ms * calibration_reference_ms / calibration_ms",
        "calibration_reference_ms": round(reference_ms, 3),
        "calibration_iterations": CALIBRATION_ITERATIONS,
        "calibration_checksum": CALIBRATION_CHECKSUM,
    }


def format_rows(measurements: Dict[str, float]) -> List[str]:
    """The report table: deterministic, sorted, one row per measured name."""
    lines: List[str] = []
    for name in sorted(measurements):
        value = measurements[name]
        if float(value).is_integer():
            lines.append("  {:<34} {:>12}".format(name, int(value)))
        else:
            lines.append("  {:<34} {:>12.3f}".format(name, value))
    return lines

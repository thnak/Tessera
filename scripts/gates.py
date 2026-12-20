#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""One-command release-gate runner.

Runs the repository gates in a documented order, streams each gate's output, and prints one summary
table (gate | status | duration). Exit codes: 0 all gates passed, 1 at least one gate failed,
2 setup failure (for example a gate script is missing or an option is invalid).

Gate order:
  1. format-version  clang-format matches the version pinned in tools/format-version.txt
  2. dependencies    license allowlist, statuses, notices, duplicate rows
  3. license-bundle  THIRD_PARTY_LICENSES.txt is up to date (adds --check)
  4. sbom            sbom.spdx.json is up to date (adds --check)
  5. action-pins     every remote GitHub Action is pinned to a full commit SHA
  6. docs            relative links/anchors, docs index, fences, sizes, ADRs
  6b. decisions      ADR metadata, supersede/amend relations, cycles, generated index/graph (#1856)
  7. source-size     C++ files within the 500-line hard limit (ratchet baseline, #327)
  7a. include-reach  no header rebuilds more translation units than its budget (include_reach.py)
  7a2. style-layering  a style area includes only the areas beneath it (check_style_layering.py)
  7a2b. foundation-layering  the foundation value layer includes and links nothing above it (check_foundation_layering.py)
  7a3. style-consumers  no target outside the allowlist links the tessera_style umbrella
  7a4. codegen-layering  a codegen area includes and links only the areas beneath it (check_codegen_layering.py)
  7b. hot-path-strings  hot-path string operations stay within the allowlist ratchet (ADR-086)
  8. enum-size       every enum class names an explicit base type (issue #734)
  9. switch-exhaustive  a switch over an enum handles every enumerator or has a `default:`
  9b. nodiscard      every public function returning std::expected is [[nodiscard]] (ADR-127)
 10. cmake-embeddable  framework CMake uses PROJECT_SOURCE_DIR, so `tessera new` builds
 11. public-api      the public surface matches scripts/public-api-baseline.txt (issue #76)
 12. pins            reproducible dependency pins + dependencies.md rows (adds --check)
 13. version-policy  a breaking RHI/IR/tessera.json change moves its version (issue #194)
 14. memory-budget   hot-type sizes and allocation counts match the recorded budget (issue #13)
 14b. hook-cost     every hook has a declared cost row in the hook cost ledger (issue #1559)
 14c. hook-link     the engine link-audit probes and hook engine objects are wired (issue #1559)
 15. preview-budget   the preview download/latency budget file is well-formed (numbers: Pages lane)
 16. release-manifest  channels, ledger and the projected update manifests (issue #193)
 16b. chart-api-coverage  the chart API coverage matrix is valid (runs before release-manifest)
 17. package         only with --archive PATH: validates the distributable archive
 18. fixtures        only with --fixtures: the gate self-tests (unittest discovery)
 19. wgsl            only with --wgsl: authored WGSL passes the pinned naga (needs naga-cli)
 20. sample-outputs  only with --sample-outputs: the samples' hand-kept OUTPUT lists match
                     tessera_codegen --list-outputs (needs a built CLI; the Linux lane runs
                     it after its full build, issue #1224)

The runner is cwd-independent (children run from the repository root) and forces UTF-8 for child
processes while making its own stdout/stderr tolerant, so it behaves the same on Windows cp1252
consoles as on Linux/macOS.

Usage:
  python -B scripts/gates.py
  python -B scripts/gates.py --only docs,pins
  python -B scripts/gates.py --archive build/package/out/tessera-0.0.1-linux-x86_64.tar.gz
  python -B scripts/gates.py --json --quiet
  python -B scripts/gates.py --jobs 1        # one gate at a time, output streamed live

Gates are independent read-only checks, so they run concurrently (--jobs, default: every core).
Each gate's output is captured and printed whole, in the documented order, as soon as it and every
gate before it have finished, so the log reads the same as a sequential run. --jobs 1 runs them one
after another and streams each gate's output live.
"""

from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional, Sequence

SCRIPTS_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPTS_DIR.parent


@dataclass(frozen=True)
class Gate:
    name: str
    script: str
    args: tuple
    description: str


BASE_GATES: List[Gate] = [
    Gate(
        "format-version",
        "check_format_version.py",
        (),
        "clang-format matches the version pinned in tools/format-version.txt",
    ),
    Gate("dependencies", "check_dependencies.py", (), "license allowlist, statuses and notices"),
    Gate("license-bundle", "gen_license_bundle.py", ("--check",), "license bundle is up to date"),
    Gate("sbom", "gen_sbom.py", ("--check",), "SPDX 2.3 SBOM is up to date"),
    Gate(
        "action-pins",
        "check_action_pins.py",
        (),
        "every remote GitHub Action in .github/ is pinned to a full commit SHA",
    ),
    Gate("docs", "check_docs.py", (), "links, anchors, docs index, fences, sizes, ADRs, RHI header changes"),
    Gate(
        "decisions",
        "check_decisions.py",
        (),
        "ADR metadata, supersede/amend relations, cycles, generated index/graph (issue #1856)",
    ),
    Gate(
        "source-size",
        "check_source_size.py",
        (),
        "C++ files stay within the 500-line hard limit (ratchet baseline, issue #327)",
    ),
    Gate(
        "include-reach",
        "include_reach.py",
        ("--check",),
        "no header is included by more translation units than scripts/include_reach_budget.json allows",
    ),
    Gate(
        "style-layering",
        "check_style_layering.py",
        (),
        "a style area includes only the areas beneath it, so the area libraries stay cycle-free",
    ),
    Gate(
        "foundation-layering",
        "check_foundation_layering.py",
        (),
        "the foundation value layer includes and links nothing above it (docs/architecture/foundation-value.md)",
    ),
    Gate(
        "style-consumers",
        "check_style_consumers.py",
        (),
        "no target outside scripts/style_consumers_allow.txt links the tessera_style umbrella",
    ),
    Gate(
        "codegen-layering",
        "check_codegen_layering.py",
        (),
        "a codegen area includes and links only the areas beneath it (docs/architecture/codegen-areas.md)",
    ),
    Gate(
        "hot-path-strings",
        "check_hot_path_strings.py",
        (),
        "hot-path string operations stay within the allowlist ratchet (ADR-086)",
    ),
    Gate(
        "enum-size",
        "check_enum_size.py",
        (),
        "every enum class names an explicit base type (issue #734)",
    ),
    Gate(
        "nodiscard",
        "check_nodiscard.py",
        (),
        "every public function returning std::expected is [[nodiscard]] (ADR-127, rule 7)",
    ),
    Gate(
        "switch-exhaustive",
        "check_switch_exhaustive.py",
        (),
        "a switch over an enum handles every enumerator or has a `default:` (issue #805)",
    ),
    Gate(
        "cmake-embeddable",
        "check_cmake_embeddable.py",
        (),
        "framework CMake does not read the top-level project's directories, so `tessera new` builds",
    ),
    Gate(
        "public-api",
        "check_public_api.py",
        ("--check",),
        "the public surface matches scripts/public-api-baseline.txt (issue #76)",
    ),
    Gate("pins", "check_pins.py", ("--check",), "reproducible pins and dependency rows"),
    Gate(
        "version-policy",
        "check_version_policy.py",
        ("--check",),
        "a breaking RHI/IR/tessera.json change moves its version (issue #194)",
    ),
    Gate(
        "memory-budget",
        "check_memory_budget.py",
        ("--check", "--no-build"),
        "hot-type sizes and allocation counts match tests/golden/perf/memory_budget.json (issue #13)",
    ),
    Gate(
        "hook-cost",
        "check_hook_cost.py",
        ("--coverage",),
        "every hook the front end accepts has a row in tests/golden/perf/hook_cost.json (issue #1559)",
    ),
    Gate(
        "hook-link",
        "check_hook_link.py",
        ("--coverage",),
        "the link-audit probes, behavior engine sources and archives the audit forbids are wired (issue #1559)",
    ),
    Gate(
        "preview-budget",
        "check_preview_budget.py",
        ("--check", "--no-build"),
        "the preview latency budgets are well-formed (numbers are measured by the Pages lane; "
        "issue #170, #395)",
    ),
    Gate(
        "chart-api-coverage",
        "chart_api_coverage.py",
        (),
        "the chart API coverage matrix (tools/chart-api-coverage.csv) is valid; low coverage is not an error",
    ),
    Gate(
        "release-manifest",
        "check_release_manifest.py",
        (),
        "channels, ledger and the projected update manifests (issue #193)",
    ),
]
OPTIONAL_GATES: List[Gate] = [
    Gate("package", "check_package.py", (), "distributable archive contents (needs --archive)"),
    Gate("fixtures", "-", (), "gate self-tests (unittest discovery, needs --fixtures)"),
    Gate("wgsl", "ci/validate_wgsl.py", (), "authored WGSL passes pinned naga (needs --wgsl)"),
    Gate(
        "sample-outputs",
        "check_sample_outputs.py",
        (),
        "samples' hand-kept OUTPUT lists match tessera_codegen --list-outputs "
        "(needs a built tessera_codegen; the Linux lane runs it after its build, "
        "issue #1224)",
    ),
]


@dataclass
class GateResult:
    name: str
    status: str  # "pass" | "fail" | "setup-error"
    exit_code: int
    duration_seconds: float
    output: str = ""


def configure_streams() -> None:
    """Keep Unicode output from crashing on legacy (cp1252) consoles."""
    for stream in (sys.stdout, sys.stderr):
        reconfigure = getattr(stream, "reconfigure", None)
        if reconfigure is not None:
            try:
                reconfigure(errors="backslashreplace")
            except (ValueError, OSError):
                pass


def child_environment() -> Dict[str, str]:
    environment = dict(os.environ)
    # Child gates print repository text; force UTF-8 so a cp1252 console cannot raise
    # UnicodeEncodeError inside a gate. The encoding of the parent's summary is handled above.
    environment["PYTHONIOENCODING"] = "utf-8"
    environment["PYTHONUTF8"] = "1"
    return environment


def gate_command(gate: Gate, repo_root: Path) -> List[str]:
    if gate.name == "fixtures":
        return [
            sys.executable,
            "-B",
            "-m",
            "unittest",
            "discover",
            "-s",
            str(repo_root / "scripts" / "tests"),
            "-p",
            "test_*.py",
            "-q",
        ]
    return [
        sys.executable,
        "-B",
        str(repo_root / "scripts" / gate.script),
        *gate.args,
    ]


def run_gate(gate: Gate, repo_root: Path, quiet: bool, capture: bool) -> GateResult:
    command = gate_command(gate, repo_root)
    script_path = repo_root / "scripts" / gate.script
    if gate.name != "fixtures" and not script_path.is_file():
        message = "gate script not found: {}".format(script_path)
        print("SETUP ERROR {}: {}".format(gate.name, message), file=sys.stderr)
        return GateResult(gate.name, "setup-error", 2, 0.0, message)

    if not quiet and not capture:
        print("== gate: {} ==".format(gate.name))
    started = time.perf_counter()
    try:
        result = subprocess.run(
            command,
            cwd=str(repo_root),
            env=child_environment(),
            text=True,
            encoding="utf-8",
            errors="replace",
            capture_output=capture or quiet,
        )
    except FileNotFoundError:
        duration = time.perf_counter() - started
        message = "could not start gate command: {}".format(command[0])
        print("SETUP ERROR {}: {}".format(gate.name, message), file=sys.stderr)
        return GateResult(gate.name, "setup-error", 2, duration, message)
    duration = time.perf_counter() - started
    output = ""
    if capture or quiet:
        output = (result.stdout or "") + (result.stderr or "")
        if not quiet and output:
            print(output, end="" if output.endswith("\n") else "\n")
    status = "pass" if result.returncode == 0 else "fail"
    return GateResult(gate.name, status, result.returncode, duration, output)


def run_gates(
    gates: Sequence[Gate], repo_root: Path, quiet: bool, capture: bool, jobs: int
) -> List[GateResult]:
    """Runs `gates` with up to `jobs` at once and returns their results in the given order.

    Concurrent gates always capture their output (interleaved streams would be unreadable); the
    output of gate i is printed once gates 0..i have finished, so the order matches a sequential run.
    """
    if jobs <= 1 or len(gates) <= 1:
        return [run_gate(gate, repo_root, quiet, capture) for gate in gates]
    with ThreadPoolExecutor(max_workers=min(jobs, len(gates))) as pool:
        futures = [pool.submit(run_gate, gate, repo_root, True, True) for gate in gates]
        results: List[GateResult] = []
        for gate, future in zip(gates, futures):
            result = future.result()
            if not quiet and not capture:
                print("== gate: {} ==".format(gate.name))
                if result.output:
                    print(result.output, end="" if result.output.endswith("\n") else "\n")
                sys.stdout.flush()
            results.append(result)
    return results


def select_gates(args: argparse.Namespace) -> List[Gate]:
    gates = list(BASE_GATES)
    if args.archive:
        gates.append(
            Gate("package", "check_package.py", ("--archive", args.archive), OPTIONAL_GATES[0].description)
        )
    if args.fixtures:
        gates.append(OPTIONAL_GATES[1])
    if args.wgsl:
        gates.append(OPTIONAL_GATES[2])
    if args.sample_outputs:
        gates.append(OPTIONAL_GATES[3])
    if not args.only:
        return gates
    requested = [name.strip() for name in args.only.split(",") if name.strip()]
    by_name = {gate.name: gate for gate in gates}
    unknown = [name for name in requested if name not in by_name]
    if unknown:
        raise SystemExit("error: unknown gate(s): {}".format(", ".join(sorted(unknown))))
    return [by_name[name] for name in requested]


def print_list() -> None:
    print("Release gates (in order):")
    for gate in BASE_GATES:
        print("  {:<15} {}".format(gate.name, gate.description))
    for gate in OPTIONAL_GATES:
        print("  {:<15} {}".format(gate.name, gate.description))


def summary_table(results: Sequence[GateResult]) -> str:
    lines = ["Gate summary", "------------"]
    lines.append("{:<15} {:<12} {:>8}".format("gate", "status", "duration"))
    for result in results:
        lines.append(
            "{:<15} {:<12} {:>8.2f}s".format(
                result.name, result.status.upper(), result.duration_seconds
            )
        )
    passed = sum(1 for result in results if result.status == "pass")
    failed = sum(1 for result in results if result.status == "fail")
    setup_errors = sum(1 for result in results if result.status == "setup-error")
    lines.append(
        "{} gate(s): {} passed, {} failed, {} setup error(s)".format(
            len(results), passed, failed, setup_errors
        )
    )
    return "\n".join(lines)


def main(argv: Optional[Sequence[str]] = None) -> int:
    configure_streams()
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument(
        "--repo-root",
        default=str(REPO_ROOT),
        help="repository root containing scripts/ (default: the checkout with this script)",
    )
    parser.add_argument("--only", default=None, metavar="NAMES", help="comma-separated gate names")
    parser.add_argument("--list", action="store_true", dest="list_gates", help="list gates and exit")
    parser.add_argument("--archive", default=None, help="run the package gate on this archive")
    parser.add_argument(
        "--fixtures", action="store_true", help="also run the gate self-tests (slow)"
    )
    parser.add_argument("--json", action="store_true", dest="as_json", help="machine-readable report")
    parser.add_argument("--quiet", action="store_true", help="summary only, no gate output")
    parser.add_argument(
        "--wgsl", action="store_true", help="also validate authored WGSL (needs naga-cli)"
    )
    parser.add_argument(
        "--sample-outputs",
        action="store_true",
        help="also check the samples' hand-kept OUTPUT lists against --list-outputs "
        "(needs a built tessera_codegen; issue #1224)",
    )
    parser.add_argument(
        "--jobs",
        "-j",
        type=int,
        default=0,
        metavar="N",
        help="gates run at once (default 0: every core; 1: sequential with live output)",
    )
    args = parser.parse_args(argv)

    repo_root = Path(args.repo_root).resolve()
    if not (repo_root / "scripts").is_dir():
        print("error: no scripts/ directory under {}".format(repo_root), file=sys.stderr)
        return 2

    if args.list_gates:
        print_list()
        return 0

    try:
        gates = select_gates(args)
    except SystemExit as error:
        print(error, file=sys.stderr)
        return 2

    capture = args.as_json or args.quiet
    jobs = args.jobs if args.jobs and args.jobs > 0 else (os.cpu_count() or 1)
    results = run_gates(gates, repo_root, args.quiet, capture, jobs)

    failed = any(result.status == "fail" for result in results)
    setup_errors = any(result.status == "setup-error" for result in results)
    exit_code = 2 if setup_errors else 1 if failed else 0

    if args.as_json:
        payload = {
            "ok": exit_code == 0,
            "gate": "aggregator",
            "gates": [
                {
                    "name": result.name,
                    "status": result.status,
                    "exit_code": result.exit_code,
                    "duration_seconds": round(result.duration_seconds, 3),
                    "output": result.output,
                }
                for result in results
            ],
            "exit_code": exit_code,
        }
        print(json.dumps(payload, indent=2, sort_keys=True))
    elif not args.quiet:
        print("")
        print(summary_table(results))
    else:
        print(summary_table(results))
    return exit_code


if __name__ == "__main__":
    sys.exit(main())

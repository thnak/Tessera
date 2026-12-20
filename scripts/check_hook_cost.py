#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Hook cost ledger (issue #1559, docs/design/hook-cost-ledger.md).

Two checks over `tests/golden/perf/hook_cost.json`:

  --coverage   static, no build: every hook the front end accepts has a ledger row. The required set is
               the core hooks named in the `TESSERA_REACT_UNKNOWN_HOOK` message of
               src/compiler/rules/src/hook_unknown.cpp plus every hook of src/compiler/analyzer/hooks-manifest.json.
               A row is either `measured` (names a probe that exists in the ledger and a fixture that
               exists on disk) or `unmeasured` (with a reason). A hook cannot be added without a row, so
               it cannot be added without a declared cost, or a written reason there is none yet.
  --check      runs the built `hook_cost_probe` and compares what it prints with the ledger. Two-sided
               like the memory budget: a hook that got more expensive fails, and so does one that got
               cheaper while the pin stayed (lower it with --update, which refuses to raise a pin).

The numbers are deterministic: sizeof of the generated component base (the ABI) and the allocation
count of one `build()` (a replaced global operator new inside one process).

Usage:
    python -B scripts/check_hook_cost.py --coverage
    python -B scripts/check_hook_cost.py --check --build-dir build/dev
    python -B scripts/check_hook_cost.py --update --build-dir build/dev

Exit codes: 0 ok, 1 a violation, 2 usage error or a missing input.
"""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LEDGER = ROOT / "tests" / "golden" / "perf" / "hook_cost.json"
MANIFEST = ROOT / "src" / "compiler" / "analyzer" / "hooks-manifest.json"
RULES = ROOT / "src" / "compiler" / "rules" / "src" / "hook_unknown.cpp"
FIXTURES = ROOT / "tests" / "fixtures" / "hook_cost"
BASELINE = "Plain"
PROBE_CANDIDATES = (
    "tests/benchmarks/memory/hook_cost_probe",
    "tests/benchmarks/memory/hook_cost_probe.exe",
    "tests/benchmarks/memory/Release/hook_cost_probe.exe",
)


def load_ledger() -> dict:
    return json.loads(LEDGER.read_text(encoding="utf-8"))


def core_hooks() -> list[str]:
    # The message is the one place the front end spells the core set; reading it keeps this check
    # from carrying a second list that could drift.
    text = RULES.read_text(encoding="utf-8")
    match = re.search(r'unknown hook[\s\S]*?are available', text)
    if not match:
        return []
    return sorted(set(re.findall(r"use[A-Z]\w*", match.group(0))))


def manifest_hooks() -> list[str]:
    data = json.loads(MANIFEST.read_text(encoding="utf-8"))
    return sorted(hook["name"] for hook in data["hooks"])


def coverage(ledger: dict) -> list[str]:
    errors: list[str] = []
    required = sorted(set(core_hooks()) | set(manifest_hooks()))
    if len(core_hooks()) < 5:
        errors.append("could not read the core hook list from " + str(RULES.relative_to(ROOT)))
    hooks = ledger.get("hooks", {})
    probes = ledger.get("probes", {})
    for name in required:
        row = hooks.get(name)
        if row is None:
            errors.append(f"{name}: no ledger row; add a measured row or an unmeasured one with a reason")
            continue
        status = row.get("status")
        if status == "measured":
            names = row.get("probes", [])
            if not names:
                errors.append(f"{name}: measured but names no probe")
            for probe in names:
                if probe not in probes:
                    errors.append(f"{name}: probe {probe} is not in the ledger's probes")
                if not (FIXTURES / f"{probe}.tsx").exists():
                    errors.append(f"{name}: fixture tests/fixtures/hook_cost/{probe}.tsx is missing")
        elif status == "unmeasured":
            if not str(row.get("reason", "")).strip():
                errors.append(f"{name}: unmeasured with no reason")
        else:
            errors.append(f"{name}: status must be measured or unmeasured, not {status!r}")
    for probe in probes:
        if not (FIXTURES / f"{probe}.tsx").exists():
            errors.append(f"probe {probe}: fixture tests/fixtures/hook_cost/{probe}.tsx is missing")
    return errors


def find_probe(build_dir: Path) -> Path | None:
    for candidate in PROBE_CANDIDATES:
        path = build_dir / candidate
        if path.exists():
            return path
    return None


def run_probe(path: Path) -> dict[str, int]:
    result = subprocess.run([str(path)], capture_output=True, text=True, check=False)
    if result.returncode != 0:
        raise SystemExit(f"hook_cost_probe failed ({result.returncode}): {result.stderr.strip()}")
    values: dict[str, int] = {}
    for line in result.stdout.splitlines():
        if "=" in line:
            key, value = line.split("=", 1)
            values[key.strip()] = int(value)
    return values


def measured(values: dict[str, int]) -> dict[str, dict[str, int]]:
    base_bytes = values[f"{BASELINE}_sizeof"]
    base_allocs = values[f"{BASELINE}_allocs"]
    rows: dict[str, dict[str, int]] = {BASELINE: {"bytes": base_bytes, "allocs": base_allocs}}
    for key in values:
        if key.endswith("_sizeof") and key != f"{BASELINE}_sizeof":
            name = key[: -len("_sizeof")]
            rows[name] = {
                "bytes": values[key] - base_bytes,
                "allocs": values[f"{name}_allocs"] - base_allocs,
            }
    return rows


def compare(ledger: dict, rows: dict[str, dict[str, int]]) -> list[str]:
    errors: list[str] = []
    pinned = ledger.get("probes", {})
    base = ledger.get("baseline", {})
    if base.get("bytes") != rows[BASELINE]["bytes"] or base.get("allocs") != rows[BASELINE]["allocs"]:
        errors.append(
            f"{BASELINE} (no hook): ledger {base.get('bytes')} B / {base.get('allocs')} allocs, "
            f"measured {rows[BASELINE]['bytes']} B / {rows[BASELINE]['allocs']} allocs"
        )
    for name in sorted(set(pinned) | (set(rows) - {BASELINE})):
        if name not in rows:
            errors.append(f"{name}: in the ledger but the probe does not print it")
            continue
        if name not in pinned:
            errors.append(f"{name}: printed by the probe but has no ledger row; declare its cost")
            continue
        for field in ("bytes", "allocs"):
            want, got = pinned[name][field], rows[name][field]
            if got > want:
                errors.append(f"{name}: {field} grew from {want} to {got} (a hook may not get more expensive unnoticed)")
            elif got < want:
                errors.append(f"{name}: {field} fell from {want} to {got}; the pin is stale, run --update")
    return errors


def update(ledger: dict, rows: dict[str, dict[str, int]]) -> list[str]:
    refused: list[str] = []
    pinned = ledger.setdefault("probes", {})
    for name, row in rows.items():
        if name == BASELINE:
            continue
        entry = pinned.setdefault(name, {"bytes": row["bytes"], "allocs": row["allocs"]})
        for field in ("bytes", "allocs"):
            if row[field] > entry[field]:
                refused.append(f"{name}: {field} would rise from {entry[field]} to {row[field]}")
            else:
                entry[field] = row[field]
    base = ledger.setdefault("baseline", {})
    for field in ("bytes", "allocs"):
        if field in base and rows[BASELINE][field] > base[field]:
            refused.append(f"{BASELINE}: {field} would rise from {base[field]} to {rows[BASELINE][field]}")
        else:
            base[field] = rows[BASELINE][field]
    if not refused:
        LEDGER.write_text(json.dumps(ledger, indent=2) + "\n", encoding="utf-8")
    return refused


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--coverage", action="store_true")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--update", action="store_true")
    parser.add_argument("--build-dir", default="build/dev")
    args = parser.parse_args()
    if not (args.coverage or args.check or args.update):
        parser.error("choose --coverage, --check or --update")
    if not LEDGER.exists():
        print(f"missing {LEDGER}", file=sys.stderr)
        return 2
    ledger = load_ledger()
    errors: list[str] = []
    if args.coverage or args.check:
        errors += coverage(ledger)
    if args.check or args.update:
        probe = find_probe(Path(args.build_dir))
        if probe is None:
            print(f"hook_cost_probe is not built under {args.build_dir}", file=sys.stderr)
            return 2
        rows = measured(run_probe(probe))
        if args.update:
            refused = update(ledger, rows)
            for message in refused:
                print("refused:", message)
            return 1 if refused else 0
        errors += compare(ledger, rows)
    for message in errors:
        print("hook-cost:", message)
    if not errors:
        print("hook-cost: ok")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())

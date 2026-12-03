#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Repeatable CPU perf reports for the guibench sample (perf-reports/README.md).

  perf_report.py collect --guibench BIN --cwd SAMPLE_DIR --build-dir BUILD --commit SHA --label NAME
                         [--layout-dump BIN] [--rows 3000] [--runs 5] [--target-seconds 4] [--dirty]
      Runs the probes under perf stat / perf record (Linux host with perf) and writes
      perf-reports/guibench/<yyyymmdd>-<sha>-<label>/.
  perf_report.py compare A B
      Prints per-scenario deltas of time, IPC and miss rates between two report directories, and the
      symbols whose cost moved most.
"""

import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

TOP_MOVERS = 8


def load(path):
    with open(os.path.join(path, "counters.json"), encoding="utf-8") as counters:
        return json.load(counters)


def top(path, scenario, name):
    rows = {}
    try:
        with open(os.path.join(path, f"top_{name}_{scenario}.tsv"), encoding="utf-8") as tsv:
            for line in list(tsv)[1:]:
                fields = line.rstrip("\n").split("\t")
                rows[fields[-1]] = float(fields[0])
    except OSError:
        pass
    return rows


def metric(record, group, key):
    if group == "iter":
        return record["per_iteration"].get(key)
    if group == "bench":
        stat = record["bench"].get(key)
    else:
        stat = record["events"].get(key)
    return stat["median"] if stat else None


def delta(a, b, percent=True):
    if a is None or b is None:
        return "n/a"
    if percent:
        return f"{(b - a) / a * 100:+.1f}%" if a else "n/a"
    return f"{b - a:+.2f}"


def fmt(value, spec):
    return "-" if value is None else format(value, spec)


def compare(args):
    a, b = load(args.a), load(args.b)
    for path in (args.a, args.b):
        with open(os.path.join(path, "meta.json"), encoding="utf-8") as meta:
            info = json.load(meta)
            print(f"{path}: {info['label']} @ {info['commit'][:9]}{' dirty' if info['dirty'] else ''}, "
                  f"rows {info['rows']}, {info['runs']} runs")
    rows = [
        ("wall ms", "bench", "median_ms", ".1f", True),
        ("UI cpu ms", "bench", "main_cpu_ms", ".1f", True),
        ("Mcycles/iter", "iter", "cycles", ".1f", True),
        ("Minstr/iter", "iter", "instructions", ".1f", True),
        ("page faults/iter", "iter", "page-faults", ".1f", True),
    ]
    rates = [
        ("IPC", "ipc", ".2f"),
        ("branch miss %", "branch_miss_pct", ".2f"),
        ("L1d miss %", "l1d_miss_pct", ".2f"),
        ("LLC miss %", "llc_miss_pct", ".1f"),
        ("L1d MPKI", "l1d_mpki", ".2f"),
        ("LLC MPKI", "llc_mpki", ".3f"),
        ("dTLB MPKI", "dtlb_mpki", ".3f"),
    ]
    for scenario in a:
        if scenario not in b:
            print(f"\n{scenario}: only in A")
            continue
        ra, rb = a[scenario], b[scenario]
        print(f"\n== {scenario}")
        print(f"  {'':16}{'A':>12}{'B':>12}{'delta':>10}")
        for label, group, key, spec, percent in rows:
            va, vb = metric(ra, group, key), metric(rb, group, key)
            scale = 1e6 if group == "iter" and key in ("cycles", "instructions") else 1.0
            va, vb = (va / scale if va is not None else None), (vb / scale if vb is not None else None)
            print(f"  {label:16}{fmt(va, spec):>12}{fmt(vb, spec):>12}{delta(va, vb, percent):>10}")
        for label, key, spec in rates:
            va, vb = ra["derived"].get(key), rb["derived"].get(key)
            print(f"  {label:16}{fmt(va, spec):>12}{fmt(vb, spec):>12}{delta(va, vb, False):>10}")
        cycles_a, cycles_b = metric(ra, "iter", "cycles"), metric(rb, "iter", "cycles")
        for name, title in (("self", "self cycles"), ("cachemiss_self", "self cache-misses")):
            ta, tb = top(args.a, scenario, name), top(args.b, scenario, name)
            if not ta and not tb:
                continue
            moved = []
            for symbol in set(ta) | set(tb):
                pa, pb = ta.get(symbol, 0.0), tb.get(symbol, 0.0)
                # Shares are of each run's own total; scaled by the run's cycles they compare costs.
                ca = pa / 100 * cycles_a / 1e6 if (name == "self" and cycles_a) else None  # per iteration
                cb = pb / 100 * cycles_b / 1e6 if (name == "self" and cycles_b) else None
                key = abs(cb - ca) if ca is not None and cb is not None else abs(pb - pa)
                moved.append((key, symbol, pa, pb, ca, cb))
            moved.sort(reverse=True)
            print(f"  symbols moved most ({title}; share A -> B, est Mcycles per iteration A -> B):")
            for _, symbol, pa, pb, ca, cb in moved[:TOP_MOVERS]:
                cost = f"  {ca:7.1f} -> {cb:7.1f} Mc" if ca is not None and cb is not None else ""
                print(f"    {pa:5.1f}% -> {pb:5.1f}%{cost}  {symbol[:90]}")
    return 0


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    collect = sub.add_parser("collect", help="run the probes under perf and write a report directory")
    collect.add_argument("--guibench", required=True, help="the guibench binary")
    collect.add_argument("--cwd", required=True, help="samples/guibench (the fonts and sheets load from there)")
    collect.add_argument("--build-dir", default=".", help="CMake build dir (compiler and flags for meta.json)")
    collect.add_argument("--commit", required=True)
    collect.add_argument("--dirty", action="store_true")
    collect.add_argument("--label", required=True)
    collect.add_argument("--notes", default="")
    collect.add_argument("--layout-dump", help="tessera_layout_dump binary; its output is layout.txt")
    collect.add_argument("--out-root", default="perf-reports/guibench")
    collect.add_argument("--rows", type=int, default=3000)
    collect.add_argument("--runs", type=int, default=5, help="runs per event group per scenario")
    collect.add_argument("--target-seconds", type=float, default=4.0, help="length of one counted run")
    collect.add_argument("--scenarios", help="comma-separated subset")
    collect.add_argument("--use-display", action="store_true", help="use $DISPLAY instead of starting Xvfb")
    diff = sub.add_parser("compare", help="compare two report directories")
    diff.add_argument("a")
    diff.add_argument("b")
    args = parser.parse_args(argv)
    if args.command == "collect":
        import perf_report_collect

        return perf_report_collect.collect(args)
    return compare(args)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

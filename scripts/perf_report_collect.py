#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Collect half of scripts/perf_report.py: runs on a Linux host with `perf` and writes one report.

It drives `guibench --bench N --bench-only SCENARIO` (samples/guibench/src/bench.cpp) under `perf
stat` and `perf record`, restricted to the UI thread (the software rasterizer's worker threads of
a GPU-less host are other threads and are reported apart). See perf-reports/README.md for the format.
"""

import datetime
import json
import os
import platform
import re
import signal
import statistics
import subprocess
import sys
import time

# The probes. Each run counts only the timed iterations (between the bench's begin and end markers);
# the iteration count is calibrated per scenario so a run lasts about --target-seconds.
SCENARIOS = ["menu", "compare", "filter", "sort", "search", "page-messages", "hover"]
SETTLE_MS = 16.0  # the two settle frames after each timed iteration, roughly
MIN_ITERATIONS, MAX_ITERATIONS = 12, 400

# At most four hardware events per group so nothing is multiplexed (a VM exposes few counters);
# software events (page-faults, task-clock) take no counter slot.
EVENT_GROUPS = [
    ["cycles", "instructions", "branches", "branch-misses"],
    ["L1-dcache-loads", "L1-dcache-load-misses", "LLC-loads", "LLC-load-misses"],
    ["dTLB-load-misses", "cache-references", "cache-misses", "page-faults", "task-clock"],
]

TOP_K = 50
RECORD_EVENTS = {"cycles": "", "cache-misses": "cachemiss_"}
BENCH_RE = re.compile(
    r"^bench (\S+) rows=(\d+) median_ms=([\d.]+) min_ms=([\d.]+) main_cpu_median_ms=([\d.]+)"
)
CHILDREN_RE = re.compile(r"^\s*([\d.]+)%\s+([\d.]+)%\s+\[(.)\]\s+(.*)$")
SELF_RE = re.compile(r"^\s*([\d.]+)%\s+\[(.)\]\s+(.*)$")


def sh(command, **kwargs):
    return subprocess.run(command, capture_output=True, text=True, **kwargs)


def summarize(values):
    return {
        "median": statistics.median(values),
        "min": min(values),
        "max": max(values),
        "n": len(values),
    }


class Runner:
    def __init__(self, args):
        self.args = args
        self.env = dict(os.environ)
        self.env.setdefault("VK_ICD_FILENAMES", "/usr/share/vulkan/icd.d/lvp_icd.json")
        self.xvfb = None

    def __enter__(self):
        if not self.args.use_display:
            self.env["DISPLAY"] = ":88"
            self.xvfb = subprocess.Popen(
                ["Xvfb", ":88", "-screen", "0", "1280x800x24"],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
            time.sleep(1.5)
        return self

    def __exit__(self, *_):
        if self.xvfb is not None:
            self.xvfb.terminate()
            self.xvfb.wait()

    def command(self, scenario, iterations):
        a = self.args
        return [
            a.guibench,
            "--rows",
            str(a.rows),
            "--bench",
            str(iterations),
            "--bench-only",
            scenario,
        ]

    def calibrate(self, scenario):
        """Iterations that make one run last about --target-seconds."""
        output = sh(self.command(scenario, 6), cwd=self.args.cwd, env=self.env).stdout
        for line in output.splitlines():
            found = BENCH_RE.match(line)
            if found:
                per_iteration = float(found[3]) + SETTLE_MS
                wanted = int(self.args.target_seconds * 1000.0 / per_iteration)
                return max(MIN_ITERATIONS, min(MAX_ITERATIONS, wanted))
        raise RuntimeError(f"no bench line for {scenario}: {output[-300:]}")

    def profiled_run(self, scenario, iterations, tool_command):
        """Runs guibench; `tool_command(pid)` is started at the bench-begin marker and interrupted at
        bench-end, so exactly the timed iterations are profiled. Returns (tool stderr, bench line)."""
        guibench = subprocess.Popen(
            self.command(scenario, iterations),
            cwd=self.args.cwd,
            env=self.env,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
        tool, bench = None, None
        for line in guibench.stdout:
            if line.startswith("bench-begin") and tool is None:
                tool = subprocess.Popen(
                    tool_command(guibench.pid),
                    stdout=subprocess.DEVNULL,
                    stderr=subprocess.PIPE,
                    text=True,
                )
            elif line.startswith("bench-end") and tool is not None:
                tool.send_signal(signal.SIGINT)
            else:
                found = BENCH_RE.match(line)
                if found:
                    bench = {"median_ms": float(found[3]), "main_cpu_ms": float(found[5])}
        guibench.wait()
        stderr = tool.communicate()[1] if tool is not None else ""
        return stderr, bench

    def stat_run(self, scenario, iterations, events):
        """One run under `perf stat -p`; returns (events of the UI thread, other threads, bench)."""
        stat_text, bench = self.profiled_run(
            scenario,
            iterations,
            lambda pid: ["perf", "stat", "-p", str(pid), "--per-thread", "-x,", "-e", ",".join(events)],
        )
        main, workers = {}, {}
        for line in stat_text.splitlines():
            fields = line.split(",")
            if len(fields) < 4 or not fields[1].replace(".", "", 1).isdigit():
                continue
            thread, value, event = fields[0], float(fields[1]), fields[3].split(":")[0]
            tid = thread.rsplit("-", 1)[-1]
            main.setdefault("_tids", {}).setdefault(tid, {})[event] = value
        # The UI thread is the thread whose tid is the process id: the lowest tid of the run.
        tids = main.pop("_tids", {})
        if tids:
            ui = min(tids, key=int)
            main = tids[ui]
            for tid, values in tids.items():
                if tid != ui:
                    for event, value in values.items():
                        workers[event] = workers.get(event, 0.0) + value
        return main, workers, bench

    def record(self, scenario, iterations, event, data_path):
        self.profiled_run(
            scenario,
            iterations,
            lambda pid: [
                "perf", "record", "-q", "-p", str(pid), "-F", "1999", "-e", event,
                "--call-graph", "fp", "-o", data_path,
            ],
        )


def parse_top(data_path, children):
    command = [
        "perf", "report", "-i", data_path, "--comm", "guibench", "--percentage", "relative",
        "--no-inline", "--stdio", "-g", "none", "--sort", "sym",
        "--children" if children else "--no-children",
    ]
    rows = []
    for line in sh(command).stdout.splitlines():
        found = (CHILDREN_RE if children else SELF_RE).match(line)
        if not found:
            continue
        symbol = " ".join(found[4 if children else 3].split())[:200]
        percent = float(found[1])
        rows.append((percent, float(found[2]) if children else percent, symbol))
    rows.sort(key=lambda row: -row[0])
    return rows[:TOP_K]


def write_tsv(path, rows, children):
    with open(path, "w", encoding="utf-8") as out:
        out.write("percent\tself_percent\tsymbol\n" if children else "percent\tsymbol\n")
        for percent, self_percent, symbol in rows:
            if children:
                out.write(f"{percent:.2f}\t{self_percent:.2f}\t{symbol}\n")
            else:
                out.write(f"{percent:.2f}\t{symbol}\n")


def derived(events):
    def ratio(numerator, denominator, scale=1.0):
        if numerator in events and denominator in events and events[denominator]:
            return events[numerator] / events[denominator] * scale
        return None

    result = {
        "ipc": ratio("instructions", "cycles"),
        "branch_miss_pct": ratio("branch-misses", "branches", 100.0),
        "l1d_miss_pct": ratio("L1-dcache-load-misses", "L1-dcache-loads", 100.0),
        "llc_miss_pct": ratio("LLC-load-misses", "LLC-loads", 100.0),
        "cache_miss_pct": ratio("cache-misses", "cache-references", 100.0),
        "l1d_mpki": ratio("L1-dcache-load-misses", "instructions", 1000.0),
        "llc_mpki": ratio("LLC-load-misses", "instructions", 1000.0),
        "dtlb_mpki": ratio("dTLB-load-misses", "instructions", 1000.0),
        "branch_mpki": ratio("branch-misses", "instructions", 1000.0),
        "loads_per_instruction": ratio("L1-dcache-loads", "instructions"),
    }
    return {key: value for key, value in result.items() if value is not None}


def collect_scenario(runner, scenario, out_dir, scratch):
    args = runner.args
    iterations = runner.calibrate(scenario)
    per_event, worker_cycles, bench_wall, bench_cpu = {}, {}, [], []
    for group in EVENT_GROUPS:
        for _ in range(args.runs):
            main, workers, bench = runner.stat_run(scenario, iterations, group)
            for event in group:
                if event in main:
                    per_event.setdefault(event, []).append(main[event])
            for event in ("cycles", "instructions"):
                if event in workers:
                    worker_cycles.setdefault(event, []).append(workers[event])
            if bench:
                bench_wall.append(bench["median_ms"])
                bench_cpu.append(bench["main_cpu_ms"])
    events = {event: summarize(values) for event, values in per_event.items()}
    medians = {event: stat["median"] for event, stat in events.items()}
    record = {
        "rows": args.rows,
        "runs": args.runs,
        "iterations": iterations,
        "events": events,
        "per_iteration": {event: stat["median"] / iterations for event, stat in events.items()},
        "derived": derived(medians),
        "workers": {event: summarize(values) for event, values in worker_cycles.items()},
        "bench": {
            "median_ms": summarize(bench_wall) if bench_wall else None,
            "main_cpu_ms": summarize(bench_cpu) if bench_cpu else None,
        },
    }
    for event, prefix in RECORD_EVENTS.items():
        data = os.path.join(scratch, f"{scenario}.{event}.data")
        runner.record(scenario, iterations, event, data)
        write_tsv(os.path.join(out_dir, f"top_{prefix}self_{scenario}.tsv"), parse_top(data, False), False)
        if event == "cycles":
            write_tsv(os.path.join(out_dir, f"top_children_{scenario}.tsv"), parse_top(data, True), True)
        os.remove(data)
    return record


def cmake_value(build_dir, key):
    try:
        with open(os.path.join(build_dir, "CMakeCache.txt"), encoding="utf-8") as cache:
            for line in cache:
                if line.startswith(key + ":"):
                    return line.split("=", 1)[1].strip()
    except OSError:
        pass
    return ""


def meta(args):
    cxx = cmake_value(args.build_dir, "CMAKE_CXX_COMPILER") or "c++"
    build_type = cmake_value(args.build_dir, "CMAKE_BUILD_TYPE")
    cpu = ""
    with open("/proc/cpuinfo", encoding="utf-8") as info:
        for line in info:
            if line.startswith("model name"):
                cpu = line.split(":", 1)[1].strip()
                break
    return {
        "label": args.label,
        "commit": args.commit,
        "dirty": args.dirty,
        "notes": args.notes,
        "date": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "compiler": sh([cxx, "--version"]).stdout.splitlines()[0] if cxx else "",
        "build_type": build_type,
        "flags": " ".join(
            part
            for part in (
                cmake_value(args.build_dir, "CMAKE_CXX_FLAGS"),
                cmake_value(args.build_dir, f"CMAKE_CXX_FLAGS_{build_type.upper()}"),
            )
            if part
        ),
        "cpu": cpu,
        "logical_cpus": os.cpu_count(),
        "kernel": platform.release(),
        "perf": sh(["perf", "--version"]).stdout.strip(),
        "rows": args.rows,
        "runs": args.runs,
        "target_seconds": args.target_seconds,
        "event_groups": EVENT_GROUPS,
        "top_k": TOP_K,
        "scope": "UI thread only (perf stat -p PID --per-thread, tid == pid), timed iterations only; "
        "worker threads under 'workers'",
    }


def summary_md(info, counters, out_dir):
    lines = [
        f"# guibench perf report: {info['label']}",
        "",
        f"Commit {info['commit']}{' (dirty)' if info['dirty'] else ''}, {info['date']}, rows {info['rows']}, "
        f"{info['runs']} runs per event group. {info['compiler']}, {info['build_type']} {info['flags']}.",
        f"{info['cpu']} ({info['logical_cpus']} logical CPUs), kernel {info['kernel']}, {info['perf']}.",
        f"Scope: {info['scope']}. {info['notes']}",
        "",
        "Counters are medians over the runs of the timed iterations only; miss rates are ratios of the medians.",
        "Mcycles, Minstr and page faults are per iteration.",
        "",
        "| scenario | iters | wall ms | UI cpu ms | Mcycles | Minstr | IPC | br miss % | L1d miss % | LLC miss % | dTLB MPKI | page faults |",
        "|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|",
    ]

    def cell(value, fmt):
        return "-" if value is None else format(value, fmt)

    for scenario, record in counters.items():
        ev, de, bench = record["events"], record["derived"], record["bench"]
        per = record["per_iteration"]
        median = lambda name: per.get(name)
        lines.append(
            "| {} | {} | {} | {} | {} | {} | {} | {} | {} | {} | {} | {} |".format(
                scenario,
                record["iterations"],
                cell(bench["median_ms"] and bench["median_ms"]["median"], ".1f"),
                cell(bench["main_cpu_ms"] and bench["main_cpu_ms"]["median"], ".1f"),
                cell(median("cycles") and median("cycles") / 1e6, ".0f"),
                cell(median("instructions") and median("instructions") / 1e6, ".0f"),
                cell(de.get("ipc"), ".2f"),
                cell(de.get("branch_miss_pct"), ".2f"),
                cell(de.get("l1d_miss_pct"), ".2f"),
                cell(de.get("llc_miss_pct"), ".1f"),
                cell(de.get("dtlb_mpki"), ".2f"),
                cell(median("page-faults"), ".0f"),
            )
        )
    lines += ["", "Top self symbols by cycles (percent of UI-thread samples):", ""]
    for scenario in counters:
        path = os.path.join(out_dir, f"top_self_{scenario}.tsv")
        with open(path, encoding="utf-8") as tsv:
            rows = [line.rstrip("\n").split("\t") for line in tsv][1:6]
        lines.append(f"- **{scenario}**: " + "; ".join(f"{p}% {s[:70]}" for p, s in rows))
    lines += ["", "Files: counters.json, top_self_*.tsv, top_children_*.tsv, top_cachemiss_self_*.tsv, layout.txt, meta.json."]
    return "\n".join(lines) + "\n"


def collect(args):
    stamp = datetime.date.today().strftime("%Y%m%d")
    out_dir = os.path.join(args.out_root, f"{stamp}-{args.commit[:9]}-{args.label}")
    os.makedirs(out_dir, exist_ok=True)
    scratch = os.path.join(out_dir, ".scratch")
    os.makedirs(scratch, exist_ok=True)
    info = meta(args)
    if args.layout_dump:
        with open(os.path.join(out_dir, "layout.txt"), "w", encoding="utf-8") as layout:
            layout.write(sh([args.layout_dump]).stdout)
    counters = {}
    only = args.scenarios.split(",") if args.scenarios else SCENARIOS
    with Runner(args) as runner:
        for scenario in only:
            print(f"collecting {scenario} ...", flush=True)
            counters[scenario] = collect_scenario(runner, scenario, out_dir, scratch)
    os.rmdir(scratch)
    with open(os.path.join(out_dir, "meta.json"), "w", encoding="utf-8") as out:
        json.dump(info, out, indent=2)
        out.write("\n")
    with open(os.path.join(out_dir, "counters.json"), "w", encoding="utf-8") as out:
        json.dump(counters, out, indent=1, sort_keys=True)
        out.write("\n")
    with open(os.path.join(out_dir, "summary.md"), "w", encoding="utf-8") as out:
        out.write(summary_md(info, counters, out_dir))
    print(out_dir)
    return 0

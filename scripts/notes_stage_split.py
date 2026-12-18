#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Repeatable UI-thread stage split for the notes sample (issue #1855).

Drives `samples/notes --script SCENE` for a fixed set of scenes and frames, reads the stage line the
script prints from `AppHost::frame_diagnostics().last()` (style, layout, paint, record, submit in
milliseconds), and prints a markdown table with the median across repeated runs. The scene set,
frame count and seed are fixed, so two runs compare the same work; the timings themselves are wall
times and vary with machine load.

  notes_stage_split.py --notes build/release/notes [--frames 120] [--seed 200]
                       [--scenes cursor,sort,typing,theme] [--repeat 3] [--json out.json]

Run it under `xvfb-run -a` on a headless Linux host (notes opens a hidden window). `VK_ICD_FILENAMES`
selects the Vulkan device, as for every windowed sample.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import statistics
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_FONT = REPO_ROOT / "tests" / "fixtures" / "fonts" / "NotoSans-Regular.ttf"
DEFAULT_CWD = REPO_ROOT / "samples" / "notes"
STAGES = ("style", "layout", "paint", "record", "submit")

FIRST_RE = re.compile(
    r"^(?P<mode>\S+)\s+(?P<scene>\S+)\s+gpu_p50=(?P<gpu_p50>[\d.]+)\s+gpu_p95=(?P<gpu_p95>[\d.]+)"
    r"\s+cpu_p50=(?P<cpu_p50>[\d.]+)\s+presented=(?P<presented>\d+)/(?P<frames>\d+)"
)
STAGE_RE = re.compile(
    r"^(?P<mode>\S+)\s+(?P<scene>\S+)\s+stage_p50_ms\s+"
    r"style=(?P<style50>[\d.]+)\s+layout=(?P<layout50>[\d.]+)\s+paint=(?P<paint50>[\d.]+)\s+"
    r"record=(?P<record50>[\d.]+)\s+submit=(?P<submit50>[\d.]+)\s+stage_p95_ms\s+"
    r"style=(?P<style95>[\d.]+)\s+layout=(?P<layout95>[\d.]+)\s+paint=(?P<paint95>[\d.]+)\s+"
    r"record=(?P<record95>[\d.]+)\s+submit=(?P<submit95>[\d.]+)"
)


def parse_output(text: str) -> dict:
    """Parses one notes --script invocation's summary lines into one record."""
    first = None
    stages = None
    for line in text.splitlines():
        found = FIRST_RE.match(line.strip())
        if found and found["scene"] not in ("", "scene"):
            first = found.groupdict()
            continue
        found = STAGE_RE.match(line.strip())
        if found:
            stages = found.groupdict()
    if first is None or stages is None:
        raise ValueError("notes did not print the stage summary line")
    record = {
        "mode": first["mode"],
        "scene": first["scene"],
        "gpu_p50": float(first["gpu_p50"]),
        "gpu_p95": float(first["gpu_p95"]),
        "cpu_p50": float(first["cpu_p50"]),
        "presented": int(first["presented"]),
        "frames": int(first["frames"]),
    }
    for stage in STAGES:
        record[f"{stage}_p50"] = float(stages[f"{stage}50"])
        record[f"{stage}_p95"] = float(stages[f"{stage}95"])
    return record


def command(args, scene: str, font: Path) -> list[str]:
    return [
        str(args.notes),
        "--seed",
        str(args.seed),
        "--font",
        str(font),
        "--script",
        scene,
        "--script-frames",
        str(args.frames),
        "--frame-target",
        args.frame_target,
    ]


def run_scene(args, scene: str, font: Path, cwd: Path) -> dict:
    runs = []
    for _ in range(args.repeat):
        completed = subprocess.run(
            command(args, scene, font),
            cwd=str(cwd),
            env=dict(os.environ),
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )
        if completed.returncode != 0:
            raise SystemExit(
                f"notes failed for {scene} (exit {completed.returncode}):\n"
                f"{completed.stdout[-1000:]}{completed.stderr[-1000:]}"
            )
        try:
            runs.append(parse_output(completed.stdout))
        except ValueError as error:
            raise SystemExit(f"{scene}: {error}\n{completed.stdout[-1000:]}") from error
    summary = {"scene": scene, "runs": runs}
    for key in ("gpu_p50", "gpu_p95", "cpu_p50"):
        summary[key] = statistics.median([run[key] for run in runs])
    for stage in STAGES:
        for suffix in ("p50", "p95"):
            key = f"{stage}_{suffix}"
            summary[key] = statistics.median([run[key] for run in runs])
    summary["total_p50"] = sum(summary[f"{stage}_p50"] for stage in STAGES)
    summary["record_submit_pct"] = (
        100.0 * (summary["record_p50"] + summary["submit_p50"]) / summary["total_p50"]
        if summary["total_p50"] > 0
        else 0.0
    )
    summary["presented"] = min(run["presented"] for run in runs)
    summary["frames"] = args.frames
    return summary


def format_table(summaries: list[dict], args) -> str:
    lines = [
        f"notes stage split: frames={args.frames} seed={args.seed} repeat={args.repeat} "
        f"target={args.frame_target}",
        "",
        "| scene | presented | gpu p50 | cpu p50 | style | layout | paint | record | submit "
        "| stages total | record+submit % |",
        "|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|",
    ]
    for row in summaries:
        lines.append(
            f"| {row['scene']} | {row['presented']}/{row['frames']} "
            f"| {row['gpu_p50']:.3f} | {row['cpu_p50']:.3f} "
            f"| {row['style_p50']:.3f} | {row['layout_p50']:.3f} | {row['paint_p50']:.3f} "
            f"| {row['record_p50']:.3f} | {row['submit_p50']:.3f} | {row['total_p50']:.3f} "
            f"| {row['record_submit_pct']:.1f}% |"
        )
    lines.append("")
    lines.append("All values except percentages are milliseconds (median of per-run p50 medians).")
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--notes", required=True, type=Path, help="path to the built notes binary")
    parser.add_argument("--font", type=Path, default=None, help="font path (default: test fixture)")
    parser.add_argument("--cwd", type=Path, default=None, help="project root (default: samples/notes)")
    parser.add_argument("--frames", type=int, default=120, help="measured frames per scene")
    parser.add_argument("--seed", type=int, default=200, help="seeded notes count")
    parser.add_argument(
        "--scenes", default="cursor,sort,typing,theme", help="comma-separated --script scenes"
    )
    parser.add_argument("--frame-target", default="off", choices=("off", "hybrid", "always"))
    parser.add_argument("--repeat", type=int, default=3, help="runs per scene (median is reported)")
    parser.add_argument("--json", type=Path, default=None, help="write the full result as JSON")
    args = parser.parse_args(argv)
    if args.frames < 1 or args.repeat < 1 or args.seed < 0:
        parser.error("--frames and --repeat must be positive and --seed non-negative")
    args.notes = args.notes.resolve()
    font = (args.font if args.font is not None else DEFAULT_FONT)
    if not font.is_absolute():
        font = REPO_ROOT / font
    cwd = args.cwd if args.cwd is not None else DEFAULT_CWD
    if not cwd.is_absolute():
        cwd = REPO_ROOT / cwd
    scenes = [scene.strip() for scene in args.scenes.split(",") if scene.strip()]
    if not scenes:
        parser.error("--scenes names no scene")
    summaries = [run_scene(args, scene, font, cwd) for scene in scenes]
    print(format_table(summaries, args))
    if args.json is not None:
        document = {
            "frames": args.frames,
            "seed": args.seed,
            "repeat": args.repeat,
            "frame_target": args.frame_target,
            "notes": str(args.notes),
            "scenes": summaries,
        }
        args.json.write_text(json.dumps(document, indent=2) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())

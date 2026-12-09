#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""One markdown template for every CI summary (cache cleanup, ccache per job, reports).

A summary is: a `### title`, an optional status word, a two-column facts table, any number of
tables, bullet notes and one collapsible block of raw output. Every workflow builds its summary
through this script so the pages look the same and a change to the layout is made once.

  ci_summary.py --title "ccache: linux" --status ok --fact "hit rate=83.2 %" --note "text"
  ci_summary.py ccache --name linux          # runs `ccache --print-stats` and renders it
  ci_summary.py --json spec.json             # {"title", "status", "facts", "tables", "notes", "raw"}

The text goes to $GITHUB_STEP_SUMMARY when it is set, else to stdout.
"""
import argparse
import json
import os
import subprocess
import sys

STATUSES = ("ok", "warn", "fail", "info")


def _cell(value):
    return str(value).replace("|", "\\|").replace("\n", " ")


def _table(headers, rows):
    out = ["| " + " | ".join(_cell(h) for h in headers) + " |"]
    out.append("|" + "|".join("---" for _ in headers) + "|")
    for row in rows:
        out.append("| " + " | ".join(_cell(c) for c in row) + " |")
    return out


def render(spec):
    """Markdown for one summary spec (a dict, see the module docstring)."""
    lines = ["### " + spec["title"]]
    status = spec.get("status")
    if status:
        if status not in STATUSES:
            raise ValueError("status must be one of " + ", ".join(STATUSES))
        lines += ["", "Status: **" + status + "**"]
    facts = spec.get("facts") or []
    if facts:
        lines += [""] + _table(["", ""], [[k, v] for k, v in facts])
    for table in spec.get("tables") or []:
        lines.append("")
        if table.get("caption"):
            lines += ["**" + table["caption"] + "**", ""]
        lines += _table(table["headers"], table["rows"])
    notes = spec.get("notes") or []
    if notes:
        lines += [""] + ["- " + n for n in notes]
    raw = spec.get("raw")
    if raw:
        lines += ["", "<details><summary>raw output</summary>", "", "```", raw.rstrip(), "```", "</details>"]
    return "\n".join(lines) + "\n"


def emit(text):
    path = os.environ.get("GITHUB_STEP_SUMMARY")
    if path:
        with open(path, "a", encoding="utf-8") as handle:
            handle.write(text + "\n")
    else:
        sys.stdout.write(text)


def _stats(binary):
    """`ccache --print-stats` as a dict of ints (tab-separated key and value lines)."""
    proc = subprocess.run([binary, "--print-stats"], capture_output=True, text=True, check=False)
    if proc.returncode != 0:
        return None, ""
    values = {}
    for line in proc.stdout.splitlines():
        key, _, value = line.partition("\t")
        if value.strip().isdigit():
            values[key] = int(value)
    return values, proc.stdout


def ccache_spec(name, binary="ccache"):
    values, raw = _stats(binary)
    if not values:
        shown = subprocess.run([binary, "--show-stats"], capture_output=True, text=True, check=False)
        return {"title": "ccache: " + name, "status": "warn",
                "notes": ["`--print-stats` is not available; raw statistics below."],
                "raw": shown.stdout or shown.stderr}
    hits = values.get("direct_cache_hit", 0) + values.get("preprocessed_cache_hit", 0)
    misses = values.get("cache_miss", 0)
    calls = hits + misses
    rate = (100.0 * hits / calls) if calls else 0.0
    size = values.get("cache_size_kibibyte", 0) / 1024.0
    cap = values.get("max_cache_size_kibibyte", 0) / 1024.0
    # A cold build is the slow case this summary exists to show: under a quarter of calls hit.
    status = "ok" if calls == 0 or rate >= 25.0 else "warn"
    notes = []
    if cap and size >= 0.9 * cap:
        notes.append("the cache is at %.0f %% of its %.0f MB cap; objects are being evicted" %
                     (100.0 * size / cap, cap))
    return {"title": "ccache: " + name, "status": status,
            "facts": [["hit rate", "%.1f %%" % rate], ["hits", hits], ["misses", misses],
                      ["cache size", "%.0f MB" % size], ["cache cap", "%.0f MB" % cap]],
            "notes": notes}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="command")
    cc = sub.add_parser("ccache", help="summary of the current ccache statistics")
    cc.add_argument("--name", required=True)
    cc.add_argument("--binary", default="ccache")
    parser.add_argument("--json", help="read the spec from a JSON file")
    parser.add_argument("--title")
    parser.add_argument("--status", choices=STATUSES)
    parser.add_argument("--fact", action="append", default=[], help="key=value")
    parser.add_argument("--note", action="append", default=[])
    args = parser.parse_args(argv)
    if args.command == "ccache":
        spec = ccache_spec(args.name, args.binary)
    elif args.json:
        with open(args.json, encoding="utf-8") as handle:
            spec = json.load(handle)
    elif args.title:
        spec = {"title": args.title, "status": args.status, "notes": args.note,
                "facts": [f.split("=", 1) for f in args.fact]}
    else:
        parser.error("give a subcommand, --json or --title")
    emit(render(spec))
    return 0


if __name__ == "__main__":
    sys.exit(main())

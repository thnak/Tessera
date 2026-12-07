"""Render the markdown tables of one results directory (the JSON files that gbdrive.py writes).

usage: python render_tables.py results/2026-12-07-a5331348c
"""
import json, sys, pathlib

STEPS = ["hover-nav", "hover-row", "click-compare", "click-filter", "click-sort", "click-menu", "page-messages", "key-search"]
APPS = ["tessera", "egui", "gpui"]

def cell(x):
    if not x or "lat_p50" not in x:
        return "-"
    miss = "" if x["ok"] == x["of"] else f" ({x['ok']}/{x['of']})"
    return f"{x['lat_p50']} ({x['lat_p90']}) / {x['cpu_p50']}{miss}"

d = pathlib.Path(sys.argv[1])
for rows in (30, 300, 3000):
    print(f"\n**{rows} rows** (p50 (p90) ms / CPU Mcycles)\n")
    print("| Step | " + " | ".join(APPS) + " |\n|---|" + "---|" * len(APPS))
    data = {a: json.loads((d / f"{a}-{rows}.json").read_text()) for a in APPS if (d / f"{a}-{rows}.json").exists()}
    for s in STEPS:
        print(f"| {s} | " + " | ".join(cell(data.get(a, {}).get(s)) for a in APPS) + " |")

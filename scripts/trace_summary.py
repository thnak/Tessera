#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Summarise clang -ftime-trace JSON files: frontend vs backend, headers, template instantiations.

    clang++ -ftime-trace -ftime-trace-granularity=500 -c foo.cpp -o foo.o   # writes foo.json
    python scripts/trace_summary.py foo.json bar.json --top 15
    python scripts/trace_summary.py *.json --json summary.json

Stdlib only; reads the Chrome trace-event JSON that clang writes (ph "X" complete events, plus the async
b/e pairs newer clang uses for Source, microsecond timestamps) and does not need ClangBuildAnalyzer. Self time is the event duration minus the durations
of events nested directly inside it on the same thread, so nested includes and instantiations are not
counted twice. Instantiation "family" buckets sum self time of Instantiate* events whose detail text
contains the pattern; they are a hint where std::format, streams or maps cost time, not an exact split.
"""

from __future__ import annotations

import argparse
import json
import sys
from collections import defaultdict
from pathlib import Path

FAMILIES = {
    "std::format": ("std::format", "basic_format_string", "__format::", "formatter<"),
    "streams": ("basic_ostringstream", "basic_stringstream", "basic_ostream", "basic_istream", "basic_stringbuf"),
    "std::map/set": ("std::map<", "std::set<", "_Rb_tree", "std::multimap<"),
    "unordered": ("unordered_map", "unordered_set", "_Hashtable"),
    "std::function": ("std::function<", "_Function_handler", "move_only_function"),
    "std::string": ("basic_string<", "basic_string_view<"),
    "std::vector": ("std::vector<", "vector<"),
    "variant/optional": ("std::variant<", "std::optional<"),
    "chrono": ("std::chrono", "chrono::"),
    "regex": ("std::regex", "basic_regex"),
    "filesystem": ("filesystem::",),
}


def load_events(path: Path) -> list[dict]:
    data = json.loads(path.read_text(encoding="utf-8"))
    evs = data["traceEvents"] if isinstance(data, dict) else data
    complete = [e for e in evs if e.get("ph") == "X" and "dur" in e]
    return complete + _pair_async(evs)


def _pair_async(evs: list[dict]) -> list[dict]:
    """Clang 21 writes "Source" (one per included file) as async begin/end pairs, not complete events.

    Pair them per (pid, tid, name) in time order; they nest like a stack, so the include tree survives.
    """
    async_evs = [e for e in evs if e.get("ph") in ("b", "e")]
    async_evs.sort(key=lambda e: (e["ts"], 0 if e["ph"] == "e" else 1))
    open_: dict[tuple, list[dict]] = defaultdict(list)
    out: list[dict] = []
    for e in async_evs:
        key = (e.get("pid"), e.get("tid"), e.get("name"))
        if e["ph"] == "b":
            open_[key].append(e)
        elif open_[key]:
            begin = open_[key].pop()
            out.append({**begin, "ph": "X", "dur": e["ts"] - begin["ts"]})
    return out


def self_times(events: list[dict]) -> list[tuple[dict, int]]:
    """Return (event, self_us) for every event, nesting resolved per (pid, tid)."""
    out: list[tuple[dict, int]] = []
    by_thread: dict[tuple, list[dict]] = defaultdict(list)
    for e in events:
        by_thread[(e.get("pid"), e.get("tid"))].append(e)
    for evs in by_thread.values():
        evs.sort(key=lambda e: (e["ts"], -e["dur"]))
        stack: list[list] = []  # [event, end, child_dur]
        for e in evs:
            end = e["ts"] + e["dur"]
            while stack and stack[-1][1] <= e["ts"]:
                done = stack.pop()
                out.append((done[0], max(0, done[0]["dur"] - done[2])))
            if stack:
                stack[-1][2] += e["dur"]
            stack.append([e, end, 0])
        while stack:
            done = stack.pop()
            out.append((done[0], max(0, done[0]["dur"] - done[2])))
    return out


def detail(e: dict) -> str:
    return str(e.get("args", {}).get("detail", ""))


def template_key(d: str) -> str:
    cut = len(d)
    for ch in "<(":
        i = d.find(ch)
        if i != -1:
            cut = min(cut, i)
    return d[:cut] or d


def summarise(paths: list[Path], top: int = 15) -> dict:
    total = defaultdict(int)
    src_self: dict[str, int] = defaultdict(int)
    src_incl: dict[str, int] = defaultdict(int)
    inst_self: dict[str, int] = defaultdict(int)
    inst_count: dict[str, int] = defaultdict(int)
    fam: dict[str, int] = defaultdict(int)
    fam_count: dict[str, int] = defaultdict(int)
    opt_func: dict[str, int] = defaultdict(int)
    for p in paths:
        evs = load_events(p)
        for e in evs:
            if e["name"].startswith("Total "):
                total[e["name"][6:]] += e["dur"]
        for e, own in self_times(evs):
            name = e["name"]
            if name == "Source":
                src_self[detail(e)] += own
                src_incl[detail(e)] += e["dur"]
            elif name in ("InstantiateClass", "InstantiateFunction"):
                d = detail(e)
                inst_self[template_key(d)] += own
                inst_count[template_key(d)] += 1
                for f, pats in FAMILIES.items():
                    if any(x in d for x in pats):
                        fam[f] += own
                        fam_count[f] += 1
            elif name == "OptFunction":
                opt_func[detail(e)] += e["dur"]

    def ms(us: int) -> float:
        return round(us / 1000.0, 1)

    def topn(d: dict[str, int], counts: dict[str, int] | None = None) -> list[dict]:
        rows = sorted(d.items(), key=lambda kv: (-kv[1], kv[0]))[:top]
        return [
            {"name": k, "ms": ms(v), **({"count": counts[k]} if counts else {})} for k, v in rows
        ]

    fe, be = total.get("Frontend", 0), total.get("Backend", 0)
    return {
        "files": len(paths),
        "total_ms": ms(total.get("ExecuteCompiler", fe + be)),
        "frontend_ms": ms(fe),
        "backend_ms": ms(be),
        "frontend_percent": round(100.0 * fe / (fe + be), 1) if fe + be else 0.0,
        "sources_self_ms": topn(src_self),
        "sources_inclusive_ms": topn(src_incl),
        "instantiations_self_ms": topn(inst_self, inst_count),
        "families_self_ms": [
            {"name": k, "ms": ms(v), "count": fam_count[k]}
            for k, v in sorted(fam.items(), key=lambda kv: (-kv[1], kv[0]))
        ],
        "opt_functions_ms": topn(opt_func),
    }


def render(res: dict) -> str:
    out = [
        f"files {res['files']}: total {res['total_ms']} ms, frontend {res['frontend_ms']} ms "
        f"({res['frontend_percent']}%), backend {res['backend_ms']} ms",
    ]
    for title, key in (
        ("Headers by self parse time", "sources_self_ms"),
        ("Template instantiations by self time (grouped by template name)", "instantiations_self_ms"),
        ("Instantiation families", "families_self_ms"),
        ("Slowest optimised functions", "opt_functions_ms"),
    ):
        out += ["", f"## {title}", "", "| name | ms | count |", "|---|---|---|"]
        for r in res[key]:
            out.append(f"| {r['name']} | {r['ms']} | {r.get('count', '')} |")
    return "\n".join(out) + "\n"


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("traces", nargs="+")
    ap.add_argument("--top", type=int, default=15)
    ap.add_argument("--json", help="also write the summary as JSON")
    args = ap.parse_args(argv)
    res = summarise([Path(t) for t in sorted(args.traces)], args.top)
    if args.json:
        Path(args.json).write_text(json.dumps(res, indent=1, sort_keys=True) + "\n", encoding="utf-8")
    sys.stdout.write(render(res))
    return 0


if __name__ == "__main__":
    sys.exit(main())

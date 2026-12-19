#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Header reach: how many translation units rebuild when one header is edited, with a budget.

    python scripts/include_reach.py                  # top 40 headers by reach
    python scripts/include_reach.py --top 100
    python scripts/include_reach.py --check          # fail when a header exceeds its budget (CI)
    python scripts/include_reach.py --update         # rewrite scripts/include_reach_budget.json
    python scripts/include_reach.py --json out.json

The reach of a header is the number of .cpp/.cc/.cxx files under src/ include/ tests/ tools/
samples/ that include it directly or transitively. That is the number of objects ninja rebuilds
after the header changes, so it is what keeps incremental builds cheap. The include graph, the
include resolution (including directory, include roots, then an unambiguous path-suffix match) and
the cycle-safe closure are the ones of scripts/include_fanin.py; read its docstring for what the
static scan over-counts (every #include counts, whatever its #if).

Budget: scripts/include_reach_budget.json holds {"default": N, "headers": {path: max}}. A header
may reach at most its own entry, or the default when it has none. --update lists every header
above the default with its current reach plus a small headroom (2%, at least 5 TUs), and drops
entries that fell under the default. Lower a number whenever a refactor shrinks a header; raising
one needs a reason in the commit message.

Exit codes: 0 within budget, 1 a header exceeds its budget, 2 usage or input error.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import include_fanin  # noqa: E402

SCAN_DIRS = ("src", "include", "tests", "tools", "samples")
BUDGET_NAME = "include_reach_budget.json"
DEFAULT_CAP = 600


def compute_reach(root: Path) -> tuple[dict[str, int], int]:
    """Header path -> number of TUs that transitively include it, and the TU count."""
    g = include_fanin.build_graph(root, SCAN_DIRS)
    closure = include_fanin.condensation_closure(g)
    reach = {g.nodes[i]: 0 for i, k in enumerate(g.kind) if k == "header"}
    tus = [i for i, k in enumerate(g.kind) if k == "tu"]
    for t in tus:
        for b in include_fanin.bits(closure[t]):
            if b != t and g.kind[b] == "header":
                reach[g.nodes[b]] += 1
    return reach, len(tus)


def load_budget(path: Path) -> tuple[int, dict[str, int]]:
    data = json.loads(path.read_text(encoding="utf-8"))
    return int(data["default"]), {k: int(v) for k, v in data.get("headers", {}).items()}


def headroom(value: int) -> int:
    return max(5, value // 50)


def render_budget(default: int, headers: dict[str, int]) -> str:
    return json.dumps({"default": default, "headers": dict(sorted(headers.items()))}, indent=2) + "\n"


def violations(reach: dict[str, int], default: int, headers: dict[str, int]) -> list[tuple[str, int, int]]:
    out = []
    for name, value in reach.items():
        limit = headers.get(name, default)
        if value > limit:
            out.append((name, value, limit))
    return sorted(out, key=lambda v: (-v[1], v[0]))


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--root", default=str(Path(__file__).resolve().parent.parent))
    ap.add_argument("--budget", help="budget file (default: scripts/" + BUDGET_NAME + ")")
    ap.add_argument("--top", type=int, default=40)
    ap.add_argument("--check", action="store_true", help="fail when a header exceeds its budget")
    ap.add_argument("--update", action="store_true", help="rewrite the budget from the current reach")
    ap.add_argument("--default", type=int, default=None, help="with --update: the default cap")
    ap.add_argument("--json", help="write {header: reach} as JSON to this path")
    args = ap.parse_args(argv)
    root = Path(args.root)
    budget_path = Path(args.budget) if args.budget else root / "scripts" / BUDGET_NAME
    reach, n_tu = compute_reach(root)
    ranked = sorted(reach.items(), key=lambda kv: (-kv[1], kv[0]))

    if args.json:
        Path(args.json).write_text(json.dumps(dict(ranked), indent=1) + "\n", encoding="utf-8")

    if args.update:
        default = args.default
        if default is None:
            default = load_budget(budget_path)[0] if budget_path.exists() else DEFAULT_CAP
        entries = {n: v + headroom(v) for n, v in ranked if v > default}
        with budget_path.open("w", encoding="utf-8", newline="\n") as handle:
            handle.write(render_budget(default, entries))
        print(f"wrote {budget_path.name}: default {default}, {len(entries)} header(s) above it")
        return 0

    print(f"{n_tu} translation units, {len(reach)} headers; reach = TUs rebuilt when the header changes")
    print(f"{'reach':>6} {'%TUs':>5}  header")
    for name, value in ranked[: args.top]:
        print(f"{value:>6} {100.0 * value / max(n_tu, 1):>5.1f}  {name}")

    if not args.check:
        return 0
    if not budget_path.exists():
        print(f"error: {budget_path} not found (run with --update)", file=sys.stderr)
        return 2
    default, headers = load_budget(budget_path)
    bad = violations(reach, default, headers)
    stale = sorted(n for n in headers if n not in reach)
    for name in stale:
        print(f"note: budget entry {name} names no header; remove it (--update)")
    slack = [n for n, v in headers.items() if n in reach and reach[n] + 3 * headroom(reach[n]) < v]
    for name in sorted(slack):
        print(f"note: {name} reaches {reach[name]} but is budgeted {headers[name]}; lower it (--update)")
    if bad:
        print("\ninclude reach over budget:", file=sys.stderr)
        for name, value, limit in bad:
            print(f"  {name}: {value} TUs, budget {limit}", file=sys.stderr)
        print(
            "Shrink the header's includes (forward declare, move bodies to the .cpp, split it), or"
            " raise its entry in scripts/" + BUDGET_NAME + " with a reason.",
            file=sys.stderr,
        )
        return 1
    print(f"include reach within budget ({len(headers)} listed header(s), default {default})")
    return 0


if __name__ == "__main__":
    sys.exit(main())

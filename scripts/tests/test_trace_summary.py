#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Self-tests for scripts/trace_summary.py (clang -ftime-trace summariser).

    python -B -m unittest discover -s scripts/tests -p "test_*.py" -v
"""

from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import trace_summary  # noqa: E402


def ev(name: str, ts: int, dur: int, detail: str = "") -> dict:
    e = {"ph": "X", "name": name, "ts": ts, "dur": dur, "pid": 1, "tid": 1}
    if detail:
        e["args"] = {"detail": detail}
    return e


class TraceSummaryTests(unittest.TestCase):
    def summarise(self, events: list[dict]) -> dict:
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "t.json"
            p.write_text(json.dumps({"traceEvents": events}), encoding="utf-8")
            return trace_summary.summarise([p], 10)

    def test_frontend_backend_split(self) -> None:
        res = self.summarise(
            [ev("Total Frontend", 0, 3000), ev("Total Backend", 0, 1000), ev("Total ExecuteCompiler", 0, 4200)]
        )
        self.assertEqual(res["frontend_percent"], 75.0)
        self.assertEqual(res["total_ms"], 4.2)

    def test_source_self_time_excludes_nested_includes(self) -> None:
        res = self.summarise(
            [ev("Source", 0, 1000, "outer.hpp"), ev("Source", 100, 300, "inner.hpp"), ev("Source", 2000, 100, "outer.hpp")]
        )
        self_ms = {r["name"]: r["ms"] for r in res["sources_self_ms"]}
        self.assertEqual(self_ms["outer.hpp"], 0.8)
        self.assertEqual(self_ms["inner.hpp"], 0.3)
        incl = {r["name"]: r["ms"] for r in res["sources_inclusive_ms"]}
        self.assertEqual(incl["outer.hpp"], 1.1)

    def test_async_source_pairs_are_nested(self) -> None:
        def b(ts: int, d: str) -> dict:
            return {"ph": "b", "name": "Source", "ts": ts, "pid": 1, "tid": 1, "id": 0, "args": {"detail": d}}

        def e(ts: int) -> dict:
            return {"ph": "e", "name": "Source", "ts": ts, "pid": 1, "tid": 1, "id": 0}

        res = self.summarise([b(0, "outer.hpp"), b(100, "inner.hpp"), e(400), e(1000)])
        self_ms = {r["name"]: r["ms"] for r in res["sources_self_ms"]}
        self.assertEqual(self_ms["outer.hpp"], 0.7)
        self.assertEqual(self_ms["inner.hpp"], 0.3)

    def test_instantiation_grouping_and_families(self) -> None:
        res = self.summarise(
            [
                ev("InstantiateClass", 0, 500, "std::map<int, int>"),
                ev("InstantiateClass", 600, 300, "std::map<char, int>"),
                ev("InstantiateFunction", 1000, 200, "std::format<int>"),
            ]
        )
        top = res["instantiations_self_ms"][0]
        self.assertEqual((top["name"], top["ms"], top["count"]), ("std::map", 0.8, 2))
        fam = {r["name"]: r["ms"] for r in res["families_self_ms"]}
        self.assertEqual(fam["std::map/set"], 0.8)
        self.assertEqual(fam["std::format"], 0.2)

    def test_nested_instantiation_not_double_counted(self) -> None:
        res = self.summarise(
            [ev("InstantiateClass", 0, 1000, "A<int>"), ev("InstantiateClass", 100, 600, "B<int>")]
        )
        rows = {r["name"]: r["ms"] for r in res["instantiations_self_ms"]}
        self.assertEqual(rows, {"A": 0.4, "B": 0.6})

    def test_render_has_sections(self) -> None:
        text = trace_summary.render(self.summarise([ev("Total Frontend", 0, 10)]))
        self.assertIn("## Headers by self parse time", text)


if __name__ == "__main__":
    unittest.main()

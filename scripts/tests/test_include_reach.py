#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Self-tests for scripts/include_reach.py (header reach and its budget).

    python -B -m unittest discover -s scripts/tests -p "test_*.py" -v
"""

from __future__ import annotations

import io
import json
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path

TESTS_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(TESTS_DIR.parent))
import include_reach  # noqa: E402

TREE = {
    "include/tessera/a.hpp": '#pragma once\n#include "tessera/b.hpp"\n',
    "include/tessera/b.hpp": "#pragma once\n#include <string>\n",
    "include/tessera/c.hpp": "#pragma once\n",
    "src/x.cpp": '#include "tessera/a.hpp"\n',
    "src/y.cpp": '#include <tessera/b.hpp>\n',
    "samples/s/z.cpp": '#include "tessera/c.hpp"\n#include "tessera/a.hpp"\n',
}


def run(root: Path, *argv: str) -> tuple[int, str, str]:
    out, err = io.StringIO(), io.StringIO()
    with redirect_stdout(out), redirect_stderr(err):
        code = include_reach.main(["--root", str(root), *argv])
    return code, out.getvalue(), err.getvalue()


class IncludeReachTests(unittest.TestCase):
    def make(self, tmp: str, budget: dict | None) -> Path:
        root = Path(tmp)
        for rel, text in TREE.items():
            p = root / rel
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text(text, encoding="utf-8")
        if budget is not None:
            (root / "scripts").mkdir()
            (root / "scripts" / include_reach.BUDGET_NAME).write_text(json.dumps(budget), encoding="utf-8")
        return root

    def test_reach_counts_transitive_tus_including_samples(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            reach, n_tu = include_reach.compute_reach(self.make(tmp, None))
        self.assertEqual(n_tu, 3)
        self.assertEqual(reach["include/tessera/a.hpp"], 2)
        self.assertEqual(reach["include/tessera/b.hpp"], 3)
        self.assertEqual(reach["include/tessera/c.hpp"], 1)

    def test_check_passes_within_budget(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = self.make(tmp, {"default": 2, "headers": {"include/tessera/b.hpp": 3}})
            code, out, _ = run(root, "--check")
        self.assertEqual(code, 0, out)

    def test_check_fails_over_default_and_over_entry(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = self.make(tmp, {"default": 1, "headers": {"include/tessera/b.hpp": 3}})
            code, _, err = run(root, "--check")
        self.assertEqual(code, 1)
        self.assertIn("include/tessera/a.hpp: 2 TUs, budget 1", err)
        self.assertNotIn("b.hpp", err)
        with tempfile.TemporaryDirectory() as tmp:
            root = self.make(tmp, {"default": 5, "headers": {"include/tessera/b.hpp": 2}})
            code, _, err = run(root, "--check")
        self.assertEqual(code, 1)
        self.assertIn("include/tessera/b.hpp: 3 TUs, budget 2", err)

    def test_update_lists_only_headers_above_default_with_headroom(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = self.make(tmp, {"default": 9, "headers": {"gone.hpp": 1}})
            code, _, _ = run(root, "--update", "--default", "1")
            data = json.loads((root / "scripts" / include_reach.BUDGET_NAME).read_text(encoding="utf-8"))
            self.assertEqual(code, 0)
            self.assertEqual(data["default"], 1)
            self.assertEqual(
                data["headers"],
                {"include/tessera/a.hpp": 2 + 5, "include/tessera/b.hpp": 3 + 5},
            )
            code, _, _ = run(root, "--check")
            self.assertEqual(code, 0)

    def test_missing_budget_is_a_usage_error(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            code, _, err = run(self.make(tmp, None), "--check")
        self.assertEqual(code, 2)
        self.assertIn("not found", err)

    def test_output_is_deterministic(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = self.make(tmp, None)
            self.assertEqual(run(root), run(root))


if __name__ == "__main__":
    unittest.main()

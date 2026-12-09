#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Self-tests for scripts/include_fanin.py (the include fan-in report).

    python -B -m unittest discover -s scripts/tests -p "test_*.py" -v

Each test writes a tiny throwaway tree and checks fan-in, resolution, cycles and determinism.
"""

from __future__ import annotations

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TESTS_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(TESTS_DIR.parent))
import include_fanin  # noqa: E402


def write_tree(root: Path, files: dict[str, str]) -> None:
    for rel, text in files.items():
        p = root / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text, encoding="utf-8")


def by_name(rows: list[dict]) -> dict[str, dict]:
    return {r["name"]: r for r in rows}


class IncludeFaninTests(unittest.TestCase):
    def analyse(self, files: dict[str, str]) -> dict:
        with tempfile.TemporaryDirectory() as tmp:
            write_tree(Path(tmp), files)
            return include_fanin.analyse(Path(tmp), 40)

    def test_transitive_fan_in(self) -> None:
        res = self.analyse(
            {
                "include/tessera/a.hpp": '#pragma once\n#include "tessera/b.hpp"\n',
                "include/tessera/b.hpp": "#pragma once\n#include <string>\n",
                "src/x.cpp": '#include "tessera/a.hpp"\n',
                "src/y.cpp": '#include "tessera/b.hpp"\n',
            }
        )
        rows = by_name(res["top_by_fan_in"])
        self.assertEqual(rows["include/tessera/a.hpp"]["fan_in"], 1)
        self.assertEqual(rows["include/tessera/b.hpp"]["fan_in"], 2)
        self.assertEqual(rows["include/tessera/b.hpp"]["percent_of_tus"], 100.0)
        std = by_name(res["std_headers"])
        self.assertEqual(std["<string>"]["tus_transitive"], 2)
        self.assertEqual(std["<string>"]["direct_includers"], 0)

    def test_cycle_is_safe_and_counts_once(self) -> None:
        res = self.analyse(
            {
                "src/p.hpp": '#include "q.hpp"\n',
                "src/q.hpp": '#include "p.hpp"\n',
                "src/m.cpp": '#include "p.hpp"\n',
            }
        )
        rows = by_name(res["top_by_fan_in"])
        self.assertEqual(rows["src/p.hpp"]["fan_in"], 1)
        self.assertEqual(rows["src/q.hpp"]["fan_in"], 1)

    def test_relative_and_module_include_roots(self) -> None:
        res = self.analyse(
            {
                "src/mod/include/mod/h.hpp": "#pragma once\n",
                "src/mod/local.hpp": '#include "../util/u.hpp"\n',
                "src/util/u.hpp": "#pragma once\n",
                "src/mod/a.cpp": '#include "local.hpp"\n#include <mod/h.hpp>\n',
            }
        )
        rows = by_name(res["top_by_fan_in"])
        self.assertEqual(rows["src/util/u.hpp"]["fan_in"], 1)
        self.assertEqual(rows["src/mod/include/mod/h.hpp"]["fan_in"], 1)
        self.assertEqual(res["unresolved"], {})

    def test_unique_suffix_fallback_but_not_when_ambiguous(self) -> None:
        res = self.analyse(
            {
                "tools/a/only.hpp": "#pragma once\n",
                "tools/a/dup.hpp": "#pragma once\n",
                "tools/b/dup.hpp": "#pragma once\n",
                "src/x.cpp": '#include "only.hpp"\n#include "dup.hpp"\n',
            }
        )
        self.assertEqual(by_name(res["top_by_fan_in"])["tools/a/only.hpp"]["fan_in"], 1)
        self.assertEqual(res["unresolved"], {"dup.hpp": 1})

    def test_external_and_unresolved(self) -> None:
        res = self.analyse(
            {"src/a.cpp": '#include <vulkan/vulkan.h>\n#include "gen/missing.hpp"\n'}
        )
        self.assertEqual(res["unresolved"], {"gen/missing.hpp": 1})
        self.assertNotIn("<vulkan/vulkan.h>", [r["name"] for r in res["std_headers"]])

    def test_wide_headers_and_heavy_std_in_headers(self) -> None:
        files = {
            "include/w.hpp": "#pragma once\n#include <iostream>\n#include <map>\n",
            "include/n.hpp": "#pragma once\n",
            "src/t1.cpp": '#include "w.hpp"\n#include "n.hpp"\n',
            "src/t2.cpp": '#include "w.hpp"\n',
            "src/t3.cpp": "int x;\n",
            "src/t4.cpp": "int y;\n",
            "src/t5.cpp": "#include <iostream>\n",
        }
        res = self.analyse(files)
        wide = [r["name"] for r in res["wide_headers_over_25_percent"]]
        self.assertEqual(wide, ["include/w.hpp"])  # 2 of 5 TUs; n.hpp is 1 of 5 = 20%
        self.assertEqual(res["heavy_std_in_headers"]["iostream"], ["include/w.hpp"])
        self.assertEqual(res["heavy_std_in_headers"]["map"], ["include/w.hpp"])
        self.assertEqual(res["heavy_std_in_headers"]["regex"], [])
        self.assertEqual(res["iostream_files"], ["include/w.hpp", "src/t5.cpp"])

    def test_comments_do_not_create_edges(self) -> None:
        res = self.analyse(
            {
                "src/h.hpp": "#pragma once\n",
                "src/a.cpp": '/*\n#include "h.hpp"\n*/\n// #include "h.hpp"\n',
            }
        )
        self.assertEqual(by_name(res["top_by_fan_in"])["src/h.hpp"]["fan_in"], 0)

    def test_size_weighted_ranking(self) -> None:
        res = self.analyse(
            {
                "src/big.hpp": "#pragma once\n" + "int a;\n" * 99,
                "src/small.hpp": "#pragma once\n",
                "src/a.cpp": '#include "big.hpp"\n#include "small.hpp"\n',
                "src/b.cpp": '#include "small.hpp"\n',
                "src/c.cpp": '#include "small.hpp"\n',
            }
        )
        self.assertEqual(res["top_by_fan_in"][0]["name"], "src/small.hpp")
        self.assertEqual(res["top_by_fan_in_x_lines"][0]["name"], "src/big.hpp")
        self.assertEqual(res["top_by_fan_in_x_lines"][0]["lines"], 100)

    def test_cli_is_deterministic(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            write_tree(
                Path(tmp),
                {"src/h.hpp": "#pragma once\n", "src/a.cpp": '#include "h.hpp"\n#include <vector>\n'},
            )
            cmd = [sys.executable, "-B", str(TESTS_DIR.parent / "include_fanin.py"), "--root", tmp]
            first = subprocess.run(cmd, capture_output=True, text=True, check=True).stdout
            second = subprocess.run(
                cmd + ["--json", str(Path(tmp) / "out.json")], capture_output=True, text=True, check=True
            ).stdout
            self.assertEqual(first, second)
            data = json.loads((Path(tmp) / "out.json").read_text(encoding="utf-8"))
            self.assertEqual(data["tus"], 1)
            self.assertIn("# Include fan-in report", first)
            self.assertNotIn(tmp, first)


if __name__ == "__main__":
    unittest.main()

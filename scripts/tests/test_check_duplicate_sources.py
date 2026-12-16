#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Self-tests for scripts/check_duplicate_sources.py.

    python -B -m unittest discover -s scripts/tests -p "test_*.py" -v

Each test writes a small compile_commands.json and runs the checker on it.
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
import check_duplicate_sources  # noqa: E402


def gcc(src: str, target: str, build: Path) -> dict:
    obj = f"CMakeFiles/{target}.dir/{Path(src).name}.o"
    return {"directory": str(build), "file": src,
            "command": f"/usr/bin/c++ -O2 -o {obj} -c {src}"}


def msvc(src: str, target: str, build: Path) -> dict:
    obj = f"CMakeFiles\\{target}.dir\\{Path(src).name}.obj"
    return {"directory": str(build), "file": src,
            "command": f"cl.exe /nologo /O2 /Fo{obj} /c {src}"}


class CheckDuplicateSourcesTests(unittest.TestCase):
    def run_checker(self, entries: list[dict], allow: str = "", report: bool = False) -> tuple[int, str]:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            build = root / "build"
            build.mkdir()
            source = root / "src"
            source.mkdir()
            fixed = []
            for e in entries:
                e = dict(e)
                e["file"] = e["file"].replace("@SRC@", str(source)).replace("@BUILD@", str(build))
                e["command"] = e["command"].replace("@SRC@", str(source)).replace("@BUILD@", str(build))
                e["directory"] = str(build)
                fixed.append(e)
            (build / "compile_commands.json").write_text(json.dumps(fixed), encoding="utf-8")
            allow_file = root / "allow.txt"
            allow_file.write_text(allow, encoding="utf-8")
            args = [str(build), "--source-dir", str(source), "--allow", str(allow_file)]
            if report:
                args.append("--report")
            out, err = io.StringIO(), io.StringIO()
            with redirect_stdout(out), redirect_stderr(err):
                code = check_duplicate_sources.main(args)
            return code, out.getvalue() + err.getvalue()

    def test_one_target_per_source_passes(self) -> None:
        b = Path("@BUILD@")
        code, out = self.run_checker([gcc("@SRC@/a.cpp", "lib_a", b), gcc("@SRC@/b.cpp", "lib_b", b)])
        self.assertEqual(code, 0, out)

    def test_source_in_two_targets_fails(self) -> None:
        b = Path("@BUILD@")
        code, out = self.run_checker([gcc("@SRC@/tools/x.cpp", "test_one", b),
                                      gcc("@SRC@/tools/x.cpp", "test_two", b)])
        self.assertEqual(code, 1)
        self.assertIn("2x tools/x.cpp: test_one, test_two", out)

    def test_msvc_object_paths_are_read(self) -> None:
        b = Path("@BUILD@")
        code, out = self.run_checker([msvc("@SRC@/x.cpp", "one", b), msvc("@SRC@/x.cpp", "two", b)])
        self.assertEqual(code, 1)
        self.assertIn("x.cpp: one, two", out)

    def test_allowed_with_reason_passes(self) -> None:
        b = Path("@BUILD@")
        code, out = self.run_checker([gcc("@SRC@/x.cpp", "a", b), gcc("@SRC@/x.cpp", "b", b)],
                                     allow="x.cpp  # variant build with other flags\n")
        self.assertEqual(code, 0, out)

    def test_allow_entry_without_reason_is_a_usage_error(self) -> None:
        b = Path("@BUILD@")
        code, _ = self.run_checker([gcc("@SRC@/x.cpp", "a", b)], allow="x.cpp\n")
        self.assertEqual(code, 2)

    def test_generated_sources_count_and_third_party_does_not(self) -> None:
        b = Path("@BUILD@")
        entries = [gcc("@BUILD@/gen/Page.cpp", "app", b), gcc("@BUILD@/gen/Page.cpp", "app_tests", b),
                   gcc("@BUILD@/_deps/zlib-src/z.c", "z1", b), gcc("@BUILD@/_deps/zlib-src/z.c", "z2", b),
                   gcc("@SRC@/third_party/y.cpp", "y1", b), gcc("@SRC@/third_party/y.cpp", "y2", b)]
        code, out = self.run_checker(entries)
        self.assertEqual(code, 1)
        self.assertIn("<build>/gen/Page.cpp", out)
        self.assertNotIn("z.c", out)
        self.assertNotIn("y.cpp", out)

    def test_report_lists_allowed_and_exits_zero(self) -> None:
        b = Path("@BUILD@")
        code, out = self.run_checker([gcc("@SRC@/x.cpp", "a", b), gcc("@SRC@/x.cpp", "b", b)],
                                     allow="x.cpp  # reason\n", report=True)
        self.assertEqual(code, 0)
        self.assertIn("2x x.cpp", out)


if __name__ == "__main__":
    unittest.main()

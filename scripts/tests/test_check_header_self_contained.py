#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Self-tests for scripts/check_header_self_contained.py (the header self-containment guard).

    python -B -m unittest discover -s scripts/tests -p "test_*.py" -v
"""

from __future__ import annotations

import shutil
import sys
import tempfile
import unittest
from pathlib import Path

TESTS_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(TESTS_DIR.parent))
import check_header_self_contained as chk  # noqa: E402


class SkipListTests(unittest.TestCase):
    def test_comments_and_blank_lines_are_ignored(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            skip = Path(tmp) / "skip.txt"
            skip.write_text("# why\n\ninclude/a.hpp  # trailing\n  include/b.hpp\n", encoding="utf-8")
            self.assertEqual(chk.load_skips(skip), {"include/a.hpp", "include/b.hpp"})

    def test_missing_file_is_empty(self) -> None:
        self.assertEqual(chk.load_skips(Path("does-not-exist.txt")), set())

    def test_repository_skip_list_names_real_headers(self) -> None:
        for rel in chk.load_skips(chk.SKIP_FILE):
            self.assertTrue((chk.REPO_ROOT / rel).is_file(), rel)


class ListHeadersTests(unittest.TestCase):
    def test_explicit_paths_keep_only_headers_sorted(self) -> None:
        got = chk.list_headers(chk.REPO_ROOT / "include", ["b.hpp", "a.cpp", "a.hpp"])
        self.assertEqual(got, ["a.hpp", "b.hpp"])

    def test_scan_finds_public_headers(self) -> None:
        got = chk.list_headers(chk.REPO_ROOT / "include", [])
        self.assertIn("include/tessera/detail/cache_line.hpp", got)

    def test_behavior_chain_is_in_the_scan_and_not_skipped(self) -> None:
        # Issue #1726: the behavior/key-bindings chain must stay in the scan (an include-order
        # lottery there is what the guard exists to catch); skipping one is a silent hole.
        chain = [
            "include/tessera/ui/behavior/behavior.hpp",
            "include/tessera/ui/behavior/window_event.hpp",
            "include/tessera/ui/behavior/window_title.hpp",
            "include/tessera/ui/input/key_bindings.hpp",
            "include/tessera/ui/scene/event_payloads.hpp",
            "include/tessera/app/behavior_binding.hpp",
            "include/tessera/app/behavior_host.hpp",
        ]
        got = chk.list_headers(chk.REPO_ROOT / "include", [])
        skips = chk.load_skips(chk.SKIP_FILE)
        for rel in chain:
            self.assertIn(rel, got, rel)
            self.assertNotIn(rel, skips, rel)


@unittest.skipUnless(shutil.which("g++") or shutil.which("clang++"), "no C++ compiler")
class CompileTests(unittest.TestCase):
    def test_detects_a_missing_std_include(self) -> None:
        cxx = shutil.which("g++") or shutil.which("clang++")
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            repo_rel = "include/tessera/__selftest_missing_include.hpp"
            header = chk.REPO_ROOT / repo_rel
            try:
                header.write_text("#pragma once\ninline std::string f();\n", encoding="utf-8")
                _, error = chk.check_one(cxx, repo_rel, work)
                self.assertIsNotNone(error)
                header.write_text("#pragma once\n#include <string>\ninline std::string f();\n",
                                  encoding="utf-8")
                _, error = chk.check_one(cxx, repo_rel, work)
                self.assertIsNone(error, error)
            finally:
                header.unlink(missing_ok=True)


if __name__ == "__main__":
    unittest.main()

#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Self-tests for scripts/check_style_consumers.py (the style umbrella consumer gate).

    python -B -m unittest discover -s scripts/tests -p "test_*.py" -v
"""

from __future__ import annotations

import io
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path

TESTS_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(TESTS_DIR.parent))
import check_style_consumers  # noqa: E402


def run(files: dict[str, str]) -> tuple[int, str]:
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        for rel, text in files.items():
            path = root / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")
        out = io.StringIO()
        with redirect_stdout(out):
            code = check_style_consumers.main(["--root", str(root)])
        return code, out.getvalue()


UMBRELLA_DEF = (
    "add_library(tessera_style INTERFACE)\n"
    "target_link_libraries(tessera_style INTERFACE tessera_style_core)\n"
)


class StyleConsumersTests(unittest.TestCase):
    def test_area_links_and_umbrella_definition_pass(self) -> None:
        code, out = run(
            {
                "src/style/CMakeLists.txt": UMBRELLA_DEF,
                "src/a/CMakeLists.txt": "target_link_libraries(a PUBLIC tessera_style_values)\n",
                "src/b/CMakeLists.txt": "# a comment about tessera_style\n",
            }
        )
        self.assertEqual(code, 0, out)

    def test_target_link_libraries_violation(self) -> None:
        code, out = run({"src/a/CMakeLists.txt": "target_link_libraries(a PRIVATE x tessera_style)\n"})
        self.assertEqual(code, 1)
        self.assertIn("'a' links the tessera_style umbrella", out)

    def test_test_helper_and_list_variable_are_attributed(self) -> None:
        code, out = run(
            {
                "tests/CMakeLists.txt": (
                    "tessera_add_test_executable(t_tests TEST t SOURCES t.cpp\n"
                    "    LIBS tessera_scene tessera_style)\n"
                    "set(_libs tessera_style)\n"
                )
            }
        )
        self.assertEqual(code, 1)
        self.assertIn("'t_tests'", out)
        self.assertIn("'_libs'", out)

    def test_allowlist_exempts_a_target(self) -> None:
        code, out = run(
            {
                "src/a/CMakeLists.txt": "target_link_libraries(w PRIVATE tessera_style)\n",
                "scripts/style_consumers_allow.txt": "# wasm\nw\n",
            }
        )
        self.assertEqual(code, 0, out)

    def test_similar_names_are_not_the_umbrella(self) -> None:
        code, out = run(
            {"src/a/CMakeLists.txt": "target_link_libraries(a PRIVATE tessera_style_theme tessera_styled)\n"}
        )
        self.assertEqual(code, 0, out)

    def test_skipped_directories_are_ignored(self) -> None:
        code, out = run({"build/x/CMakeLists.txt": "target_link_libraries(a PRIVATE tessera_style)\n"})
        self.assertEqual(code, 0, out)


if __name__ == "__main__":
    unittest.main()

#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Self-tests for scripts/check_codegen_layering.py (codegen area layering).

    python -B -m unittest discover -s scripts/tests -p "test_*.py" -v
"""

from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

TESTS_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(TESTS_DIR.parent))
import check_codegen_layering as gate  # noqa: E402

BASE = "src/compiler/codegen/"


def tree(files: dict[str, str]) -> list[str]:
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        for rel, text in files.items():
            path = root / BASE / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")
        return gate.problems_of(root)


def area_cmake(area: str, links: str = "") -> dict[str, str]:
    name = f"src/{area}/CMakeLists.txt"
    link = f"target_link_libraries(tessera_codegen_{area} PUBLIC {links})\n" if links else ""
    return {name: f"add_library(tessera_codegen_{area} STATIC a.cpp)\n{link}"}


def all_areas(**links: str) -> dict[str, str]:
    files: dict[str, str] = {
        "CMakeLists.txt": f"foreach (area IN ITEMS {' '.join(gate.AREAS)})\nendforeach ()\n"
    }
    for area in gate.AREAS:
        files.update(area_cmake(area, links.get(area, "")))
    return files


class IncludeTests(unittest.TestCase):
    def test_clean_tree_passes(self) -> None:
        files = all_areas(expr="tessera_codegen_core")
        files["src/expr/a.cpp"] = '#include "core/codegen_internal.hpp"\n#include "b.hpp"\n'
        self.assertEqual(tree(files), [])

    def test_include_of_a_higher_area_is_reported(self) -> None:
        files = all_areas()
        files["src/core/a.cpp"] = '#include "expr/emit_expr.hpp"\n'
        found = tree(files)
        self.assertEqual(len(found), 1)
        self.assertIn("area 'core' includes 'expr/emit_expr.hpp' from the higher area 'expr'", found[0])

    def test_include_of_a_lower_area_passes(self) -> None:
        files = all_areas()
        files["src/module/a.cpp"] = '#include "core/codegen_internal.hpp"\n'
        self.assertEqual(tree(files), [])

    def test_loose_source_file_is_reported(self) -> None:
        files = all_areas()
        files["src/emit_expr.cpp"] = "\n"
        found = tree(files)
        self.assertEqual(len(found), 1)
        self.assertIn("outside an area folder", found[0])

    def test_unknown_folder_is_reported(self) -> None:
        files = all_areas()
        files["src/misc/a.cpp"] = "\n"
        found = tree(files)
        self.assertEqual(len(found), 1)
        self.assertIn("not an area folder", found[0])

    def test_public_header_may_not_name_a_private_header(self) -> None:
        files = all_areas()
        files["include/tessera/compiler/codegen/codegen.hpp"] = '#include "core/emit_common.hpp"\n'
        found = tree(files)
        self.assertEqual(len(found), 1)
        self.assertIn("public header", found[0])


class LinkTests(unittest.TestCase):
    def test_link_to_a_lower_area_passes(self) -> None:
        self.assertEqual(tree(all_areas(plan="tessera_codegen_reads tessera_codegen_expr")), [])

    def test_link_to_a_higher_area_is_reported(self) -> None:
        found = tree(all_areas(core="tessera_codegen_expr"))
        self.assertEqual(len(found), 1)
        self.assertIn("'tessera_codegen_core' links 'tessera_codegen_expr'", found[0])

    def test_umbrella_link_is_reported(self) -> None:
        found = tree(all_areas(expr="tessera_codegen"))
        self.assertEqual(len(found), 1)
        self.assertIn("umbrella", found[0])

    def test_foreign_library_is_reported(self) -> None:
        found = tree(all_areas(core="tessera_ir tessera_scene"))
        self.assertEqual(len(found), 1)
        self.assertIn("reads the IR only", found[0])

    def test_missing_area_cmake_is_reported(self) -> None:
        files = all_areas()
        del files["src/forms/CMakeLists.txt"]
        found = tree(files)
        self.assertEqual(len(found), 1)
        self.assertIn("missing area CMakeLists.txt", found[0])


class RegistrationTests(unittest.TestCase):
    def test_foreach_must_list_the_areas_in_order(self) -> None:
        files = all_areas()
        files["CMakeLists.txt"] = "foreach (area IN ITEMS expr core)\nendforeach ()\n"
        found = tree(files)
        self.assertEqual(len(found), 1)
        self.assertIn("the area foreach lists", found[0])

    def test_real_tree_is_clean(self) -> None:
        root = Path(__file__).resolve().parent.parent.parent
        self.assertEqual(gate.problems_of(root), [])


if __name__ == "__main__":
    unittest.main()

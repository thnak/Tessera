#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Self-tests for scripts/check_style_layering.py (area layering and the cascade-free libraries).

    python -B -m unittest discover -s scripts/tests -p "test_*.py" -v
"""

from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

TESTS_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(TESTS_DIR.parent))
import check_style_layering  # noqa: E402


def problems(files: dict[str, str]) -> list[str]:
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        for rel, text in files.items():
            path = root / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")
        return check_style_layering.cascade_free_problems(root)


class CascadeFreeTests(unittest.TestCase):
    def test_computed_include_and_link_pass(self) -> None:
        self.assertEqual(
            problems(
                {
                    "src/ui/paint/a.cpp": '#include "tessera/ui/style/computed/computed_style.hpp"\n',
                    "src/ui/paint/CMakeLists.txt": (
                        "target_link_libraries(tessera_paint PUBLIC tessera_scene tessera_style_computed)\n"
                    ),
                }
            ),
            [],
        )

    def test_cascade_include_is_reported(self) -> None:
        found = problems(
            {"include/tessera/ui/layout/a.hpp": '#include "tessera/ui/style/properties/cascade.hpp"\n'}
        )
        self.assertEqual(len(found), 1)
        self.assertIn("'properties' header", found[0])

    def test_stylesheet_link_is_reported_for_the_library_only(self) -> None:
        found = problems(
            {
                "src/ui/text/CMakeLists.txt": (
                    "target_link_libraries(tessera_text PUBLIC tessera_style_stylesheet)\n"
                    "target_link_libraries(text_tests PRIVATE tessera_style_stylesheet)\n"
                )
            }
        )
        self.assertEqual(len(found), 1)
        self.assertIn("'tessera_text' links 'tessera_style_stylesheet'", found[0])

    def test_umbrella_link_is_reported(self) -> None:
        found = problems(
            {"src/ui/scene/CMakeLists.txt": "target_link_libraries(tessera_scene PUBLIC tessera_style)\n"}
        )
        self.assertEqual(len(found), 1)

    def test_other_directories_may_use_the_cascade(self) -> None:
        self.assertEqual(
            problems({"src/ui/frame/a.cpp": '#include "tessera/ui/style/stylesheet/scene_style.hpp"\n'}),
            [],
        )


if __name__ == "__main__":
    unittest.main()

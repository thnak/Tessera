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


class AnimationRuntimeTests(unittest.TestCase):
    def test_parser_areas_are_allowed(self) -> None:
        self.assertEqual(
            problems(
                {
                    "src/ui/animation/a.cpp": '#include "tessera/ui/style/values/typed_parse.hpp"\n',
                    "src/ui/animation/CMakeLists.txt": (
                        "target_link_libraries(tessera_animation PUBLIC tessera_easing\n"
                        "    tessera_style_computed tessera_style_assign tessera_style_values)\n"
                    ),
                }
            ),
            [],
        )

    def test_stylesheet_and_selector_includes_are_reported(self) -> None:
        found = problems(
            {
                "include/tessera/ui/animation/a.hpp": (
                    '#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"\n'
                ),
                "src/ui/animation/b.cpp": '#include "tessera/ui/style/selector/selector.hpp"\n',
            }
        )
        self.assertEqual(len(found), 2)
        self.assertTrue(any("'stylesheet' header" in line for line in found))
        self.assertTrue(any("'selector' header" in line for line in found))

    def test_cascade_link_is_reported_for_the_library_and_its_helpers(self) -> None:
        found = problems(
            {
                "src/ui/animation/CMakeLists.txt": (
                    "target_link_libraries(tessera_animation PUBLIC tessera_style_properties)\n"
                    "target_link_libraries(tessera_animation_loop PUBLIC tessera_style)\n"
                    "target_link_libraries(animation_tests PRIVATE tessera_style_theme)\n"
                )
            }
        )
        self.assertEqual(len(found), 2)
        self.assertIn("'tessera_animation' links 'tessera_style_properties'", found[0])
        self.assertIn("'tessera_animation_loop' links 'tessera_style'", found[1])

    def test_the_style_resolver_library_may_link_the_stylesheet(self) -> None:
        self.assertEqual(
            problems(
                {
                    "src/ui/animation_style/CMakeLists.txt": (
                        "target_link_libraries(tessera_animation_style PUBLIC\n"
                        "    tessera_animation tessera_style_stylesheet)\n"
                    ),
                    "src/ui/animation_style/a.cpp": (
                        '#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"\n'
                    ),
                }
            ),
            [],
        )


if __name__ == "__main__":
    unittest.main()
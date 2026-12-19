#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Self-tests for scripts/check_foundation_layering.py.

    python -B -m unittest discover -s scripts/tests -p "test_*.py" -v
"""

from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

TESTS_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(TESTS_DIR.parent))
import check_foundation_layering  # noqa: E402


def run(files: dict[str, str]) -> list[str]:
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        (root / "include" / "tessera" / "foundation").mkdir(parents=True)
        (root / "src" / "foundation").mkdir(parents=True)
        for rel, text in files.items():
            path = root / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")
        return check_foundation_layering.include_problems(root) + check_foundation_layering.link_problems(root)


class FoundationLayeringTests(unittest.TestCase):
    def test_standard_and_own_includes_pass(self) -> None:
        self.assertEqual(
            run(
                {
                    "include/tessera/foundation/value/a.hpp": (
                        '#include "tessera/foundation/value/b.hpp"\n'
                        '#include "tessera/detail/text_util.hpp"\n#include <string>\n'
                    ),
                    "src/foundation/value/a.cpp": '#include "tessera/foundation/value/a.hpp"\n',
                }
            ),
            [],
        )

    def test_style_include_fails(self) -> None:
        found = run({"include/tessera/foundation/value/a.hpp": '#include "tessera/ui/style/color/color.hpp"\n'})
        self.assertEqual(len(found), 1)
        self.assertIn("tessera/ui/style/color/color.hpp", found[0])

    def test_scene_and_rhi_includes_fail(self) -> None:
        found = run(
            {
                "src/foundation/value/a.cpp": '#include "tessera/ui/scene/node_fwd.hpp"\n',
                "include/tessera/foundation/value/b.hpp": '#include "tessera/rendering/rhi/types.hpp"\n',
            }
        )
        self.assertEqual(len(found), 2)

    def test_angle_tessera_include_fails(self) -> None:
        self.assertEqual(len(run({"src/foundation/value/a.cpp": "#include <tessera/ui/x.hpp>\n"})), 1)

    def test_link_to_a_higher_target_fails(self) -> None:
        found = run(
            {"src/foundation/value/CMakeLists.txt": "target_link_libraries(tessera_value PUBLIC tessera_scene)\n"}
        )
        self.assertEqual(len(found), 1)
        self.assertIn("tessera_scene", found[0])

    def test_no_link_passes(self) -> None:
        self.assertEqual(
            run({"src/foundation/value/CMakeLists.txt": "add_library(tessera_value STATIC a.cpp)\n"}), []
        )


if __name__ == "__main__":
    unittest.main()

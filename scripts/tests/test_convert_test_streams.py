#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Self-tests for scripts/convert_test_streams.py.

    python -B -m unittest discover -s scripts/tests -p "test_convert_test_streams.py" -v
"""

from __future__ import annotations

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPTS_DIR = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(SCRIPTS_DIR))

import convert_test_streams as conv  # noqa: E402

HEADER = '#include <iostream>\n#include <string>\n\nint main() {\n'


def convert(body: str, header: str = HEADER) -> tuple[str | None, str]:
    return conv.convert_text(header + body + "}\n")


class ConvertTextTests(unittest.TestCase):
    def test_cerr_statement_is_rewritten(self) -> None:
        new, reason = convert('    std::cerr << "FAIL: " << 5 << "\\n";\n')
        self.assertEqual(reason, "ok")
        self.assertIn('tessera::testing::err() << "FAIL: " << 5 << "\\n";', new)
        self.assertNotIn("<iostream>", new)
        self.assertIn(conv.NEW_INCLUDE, new)

    def test_cout_maps_to_out(self) -> None:
        new, _ = convert('    std::cout << "x" << 1;\n')
        self.assertIn("tessera::testing::out() << ", new)

    def test_endl_and_flush_are_mapped(self) -> None:
        new, reason = convert('    std::cerr << "a" << std::endl;\n    std::cout << "b" << std::flush;\n')
        self.assertEqual(reason, "ok")
        self.assertIn('err() << "a" << "\\n";', new)
        self.assertIn('out() << "b";', new)

    def test_if_without_braces_and_else(self) -> None:
        new, reason = convert('    if (x) std::cerr << "a";\n    else std::cerr << "b";\n')
        self.assertEqual(reason, "ok")
        self.assertEqual(new.count("tessera::testing::err()"), 2)

    def test_multiline_statement_and_nested_parens(self) -> None:
        new, reason = convert('    std::cerr << "a"\n              << f(1, (2 << 3)) << "\\n";\n')
        self.assertEqual(reason, "ok")
        self.assertIn("f(1, (2 << 3))", new)

    def test_strings_and_comments_are_ignored(self) -> None:
        body = '    // std::cerr << std::hex << 1;\n    const char* s = "std::cerr std::setw";\n    std::cerr << s;\n'
        new, reason = convert(body)
        self.assertEqual(reason, "ok")
        self.assertIn('"std::cerr std::setw"', new)

    def test_raw_string_is_ignored(self) -> None:
        new, reason = convert('    const char* s = R"x(std::hex)x";\n    std::cerr << s;\n')
        self.assertEqual(reason, "ok")

    def test_unsupported_facilities_are_left_alone(self) -> None:
        for facility in ("std::hex", "std::setw", "std::setprecision", "std::fixed", "std::ios",
                         "std::cin", "std::ostringstream", "std::ostream", "std::ifstream"):
            with self.subTest(facility=facility):
                new, reason = convert(f'    std::cerr << "a";\n    auto v = {facility};\n')
                self.assertIsNone(new)
                self.assertIn(facility, reason)

    def test_using_namespace_std_is_left_alone(self) -> None:
        new, reason = convert("    using namespace std;\n    cerr << 1;\n")
        self.assertIsNone(new)

    def test_stream_not_at_statement_start(self) -> None:
        new, reason = convert('    return std::cerr << "a", 1;\n')
        self.assertIsNone(new)
        self.assertIn("start of a statement", reason)

    def test_stream_passed_as_argument(self) -> None:
        new, reason = convert("    dump(std::cerr);\n")
        self.assertIsNone(new)

    def test_macro_body_is_left_alone(self) -> None:
        new, reason = conv.convert_text('#include <iostream>\n#define BAD(x) \\\n    std::cerr << (x) << "\\n"\n')
        self.assertIsNone(new)

    def test_include_goes_into_the_quoted_block(self) -> None:
        text = '#include "a/b.hpp"\n\n#include <iostream>\n\nint main() { std::cerr << 1; }\n'
        new, _ = conv.convert_text(text)
        self.assertTrue(new.startswith('#include "a/b.hpp"') or new.startswith(conv.NEW_INCLUDE))
        self.assertEqual(new.count(conv.NEW_INCLUDE), 1)
        self.assertNotIn("<iostream>", new)

    def test_file_without_iostream_is_not_a_candidate(self) -> None:
        new, reason = conv.convert_text("int main() {}\n")
        self.assertIsNone(new)

    def test_conversion_is_idempotent_input_has_no_iostream(self) -> None:
        new, _ = convert('    std::cerr << 1;\n')
        again, reason = conv.convert_text(new)
        self.assertIsNone(again)
        self.assertEqual(reason, "no <iostream> include")


class CommandLineTests(unittest.TestCase):
    def make_tree(self, root: Path) -> None:
        (root / "tests/unit").mkdir(parents=True)
        (root / "tests/golden").mkdir(parents=True)
        (root / "tests/unit/a_tests.cpp").write_text('#include <iostream>\nint main() { std::cerr << 1 << "\\n"; }\n')
        (root / "tests/unit/b_tests.cpp").write_text('#include <iostream>\n#include <sstream>\nstd::ostringstream o;\n')
        (root / "tests/golden/g.cpp").write_text('#include <iostream>\nint main() { std::cerr << 1; }\n')

    def run_tool(self, root: Path, *extra: str) -> str:
        done = subprocess.run([sys.executable, "-B", str(SCRIPTS_DIR / "convert_test_streams.py"),
                               "--root", str(root), *extra], capture_output=True, text=True, check=True)
        return done.stdout

    def test_dry_run_writes_nothing_and_counts(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self.make_tree(root)
            before = (root / "tests/unit/a_tests.cpp").read_text()
            out = self.run_tool(root)
            self.assertIn("convertible: 1", out)
            self.assertIn("not convertible: 2", out)
            self.assertEqual((root / "tests/unit/a_tests.cpp").read_text(), before)

    def test_apply_writes_only_convertible_files(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self.make_tree(root)
            self.run_tool(root, "--apply")
            self.assertIn("tessera::testing::err()", (root / "tests/unit/a_tests.cpp").read_text())
            self.assertIn("<iostream>", (root / "tests/unit/b_tests.cpp").read_text())
            self.assertIn("<iostream>", (root / "tests/golden/g.cpp").read_text())

    def test_sample_spreads_over_directories(self) -> None:
        items = [(Path(f"tests/{d}/f{i}.cpp"), "x", "ok") for d in "abc" for i in range(3)]
        picked = conv.sample(items, 4)
        self.assertEqual([p.parent.name for p in picked], ["a", "b", "c", "a"])


if __name__ == "__main__":
    unittest.main()

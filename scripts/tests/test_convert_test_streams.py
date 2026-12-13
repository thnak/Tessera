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
        # The six with a header spelling (hex/dec/fixed/setprecision/setw/left/right) refuse here
        # too: used outside a converted chain they are just as unconvertible as the rest.
        for facility in ("std::hex", "std::setw", "std::setprecision", "std::fixed", "std::left",
                         "std::right", "std::ios", "std::cin", "std::ostream", "std::ifstream"):
            with self.subTest(facility=facility):
                new, reason = convert(f'    std::cerr << "a";\n    auto v = {facility};\n')
                self.assertIsNone(new)
                self.assertIn(facility, reason)

    def test_hex_dec_in_chain_convert(self) -> None:
        new, reason = convert('    std::cerr << "h=0x" << std::hex << h << std::dec << "\\n";\n')
        self.assertEqual(reason, "ok")
        self.assertIn('err() << "h=0x" << tessera::testing::hex << h << tessera::testing::dec << "\\n";', new)

    def test_fixed_setprecision_in_chain_convert(self) -> None:
        new, reason = convert('    std::cout << std::fixed << std::setprecision(3) << x << "\\n";\n')
        self.assertEqual(reason, "ok")
        self.assertIn("out() << tessera::testing::fixed << tessera::testing::setprecision(3) << x", new)

    def test_setprecision_variable_argument_is_refused(self) -> None:
        new, reason = convert('    std::cout << std::setprecision(prec) << x;\n')
        self.assertIsNone(new)
        self.assertIn("setprecision", reason)

    def test_setprecision_expression_argument_is_refused(self) -> None:
        new, reason = convert('    std::cout << std::setprecision(1 + 2) << x;\n')
        self.assertIsNone(new)
        self.assertIn("setprecision", reason)

    def test_setw_left_right_in_chain_convert(self) -> None:
        new, reason = convert('    std::cout << std::left << std::setw(34) << name << std::right << std::fixed << std::setw(7) << x << "\\n";\n')
        self.assertEqual(reason, "ok")
        self.assertIn("out() << tessera::testing::left << tessera::testing::setw(34) << name << tessera::testing::right << tessera::testing::fixed << tessera::testing::setw(7) << x", new)
        self.assertNotIn("<iostream>", new)

    def test_setw_variable_argument_is_refused(self) -> None:
        new, reason = convert('    std::cout << std::setw(w) << x;\n')
        self.assertIsNone(new)
        self.assertIn("setw", reason)

    def test_setw_expression_argument_is_refused(self) -> None:
        new, reason = convert('    std::cout << std::setw(1 + 2) << x;\n')
        self.assertIsNone(new)
        self.assertIn("setw", reason)

    def test_setw_negative_literal_is_refused(self) -> None:
        new, reason = convert('    std::cout << std::setw(-3) << x;\n')
        self.assertIsNone(new)
        self.assertIn("setw", reason)

    def test_setw_outside_a_chain_is_refused(self) -> None:
        new, _ = convert('    apply(std::setw(4));\n    std::cerr << "a";\n')
        self.assertIsNone(new)

    def test_manipulator_outside_a_chain_is_refused(self) -> None:
        # Passed on, or applied in a statement that did not convert: the spelling would not compile
        # against the header, so the file stays on <iostream> however convertible the rest is.
        for body in ('    apply(std::hex);\n    std::cerr << "a";\n',
                     '    auto& s = std::cerr;\n    s << std::hex << 1;\n',
                     '    apply(std::left);\n    std::cerr << "a";\n'):
            with self.subTest(body=body):
                new, _ = convert(body)
                self.assertIsNone(new)

    def test_other_manipulators_stay_refused_in_a_chain(self) -> None:
        # setfill/left-alikes stay refused: the header fixes a space fill, so setw sites that set
        # a fill character keep <iostream> (batch 6 scope guard).
        for manip in ("std::scientific", "std::setfill('0')", "std::internal", "std::uppercase"):
            with self.subTest(manip=manip):
                new, reason = convert(f'    std::cout << {manip} << x;\n')
                self.assertIsNone(new)
                self.assertIn(manip.split("(")[0], reason)

    def test_using_namespace_std_is_left_alone(self) -> None:
        new, reason = convert("    using namespace std;\n    cerr << 1;\n")
        self.assertIsNone(new)

    def test_using_namespace_chrono_literals_converts(self) -> None:
        # `using namespace std::chrono_literals` brings in no stream facility; the bare-`std`
        # alternative must not fire on the `std` inside it (live_capsule_tests.cpp shape).
        new, reason = convert("    using namespace std::chrono_literals;\n    std::cerr << 1;\n")
        self.assertEqual(reason, "ok")

    def test_stream_after_preprocessor_boundary_converts(self) -> None:
        for boundary in ("#endif\n", "#else\n", "#endif // FEATURE\n"):
            with self.subTest(boundary=boundary):
                new, reason = convert(
                    "    return 0;\n" + boundary + '    std::cout << "ok\\n";\n')
                self.assertEqual(reason, "ok")
                self.assertIn('out() << "ok\\n";', new)

    def test_stream_inside_preprocessor_branch_converts(self) -> None:
        new, reason = convert('#if defined(X)\n    std::cout << "a";\n#else\n    std::cout << "b";\n#endif\n')
        self.assertEqual(reason, "ok")
        self.assertEqual(new.count("tessera::testing::out()"), 2)

    def test_stream_after_ternary_comma_is_refused(self) -> None:
        # The app_host_chrome shape: a stream as a comma-expression operand inside a return is a
        # genuine mid-expression use; the mechanical rewrite is not auditable, so it stays refused.
        new, reason = convert('    return failures == 0 ? (std::cout << "ok\\n", 0) : 1;\n')
        self.assertIsNone(new)
        self.assertIn("start of a statement", reason)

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


class OstringstreamTests(unittest.TestCase):
    READ_FILE = (
        '#include <iostream>\n#include <fstream>\n#include <sstream>\n#include <string>\n\n'
        'std::string read_file(const char* path) {\n'
        '    std::ifstream in(path, std::ios::binary);\n'
        '    std::ostringstream text;\n'
        '    text << in.rdbuf();\n'
        '    return text.str();\n'
        '}\n')

    def test_read_file_idiom_converts(self) -> None:
        new, reason = conv.convert_text(self.READ_FILE)
        self.assertEqual(reason, "ok")
        self.assertIn("tessera::testing::TextBuilder text;", new)
        self.assertIn("text << in.rdbuf();", new)  # kept: the header drains the streambuf
        self.assertIn("return text.str();", new)
        self.assertNotIn("<iostream>", new)
        self.assertIn(conv.NEW_INCLUDE, new)
        self.assertIn("#include <fstream>", new)  # file streams ride on their own include
        self.assertNotIn("std::ostringstream", new)

    def test_ostringstream_with_constructor_argument_is_refused(self) -> None:
        for body in ('    std::ostringstream text("seed");\n    text << in.rdbuf();\n',
                     '    std::ostringstream text(std::ios::binary);\n    text << in.rdbuf();\n'):
            with self.subTest(body=body):
                new, reason = conv.convert_text(
                    '#include <iostream>\n#include <fstream>\n#include <sstream>\n\nint main() {\n' + body + '}\n')
                self.assertIsNone(new)
                self.assertIn("ostringstream", reason)

    def test_ostringstream_passed_away_or_set_is_refused(self) -> None:
        bodies = [
            '    std::ostringstream text;\n    dump(text);\n',          # passed as an argument
            '    std::ostringstream text;\n    text.str("reseed");\n',  # the .str(x) setter
            '    std::ostringstream text;\n    return text.rdbuf();\n',  # member call other than .str()
            '    std::ostringstream text;\n    std::string s = text;\n',  # spelling conversion
        ]
        for body in bodies:
            with self.subTest(body=body):
                new, reason = conv.convert_text(
                    '#include <iostream>\n#include <sstream>\n\nint main() {\n' + body + '}\n')
                self.assertIsNone(new)
                self.assertIn("ostringstream", reason)

    def test_manipulator_in_chain_is_refused(self) -> None:
        # scientific has no tessera::testing spelling; the chain stays refused (batches 5-6 added
        # the six spellings the header provides, setw/left/right included -- see below).
        new, reason = conv.convert_text(
            '#include <iostream>\n#include <fstream>\n#include <sstream>\n\nint main() {\n'
            '    std::ifstream in("x", std::ios::binary);\n'
            '    std::ostringstream text;\n'
            '    text << std::scientific << in.rdbuf();\n'
            '    return text.str().empty() ? 1 : 0;\n}\n')
        self.assertIsNone(new)
        self.assertIn("std::scientific", reason)

    def test_setw_in_ostringstream_chain_converts(self) -> None:
        # Batch 6: TextBuilder carries pending width, and a streambuf drain neither pads nor
        # consumes it (the header documents the iostream behaviour it mirrors).
        new, reason = conv.convert_text(
            '#include <iostream>\n#include <fstream>\n#include <sstream>\n\nint main() {\n'
            '    std::ifstream in("x", std::ios::binary);\n'
            '    std::ostringstream text;\n'
            '    text << std::left << std::setw(4) << seat << std::right << in.rdbuf();\n'
            '    return text.str().empty() ? 1 : 0;\n}\n')
        self.assertEqual(reason, "ok")
        self.assertIn("text << tessera::testing::left << tessera::testing::setw(4) << seat << tessera::testing::right << in.rdbuf();", new)

    def test_hex_in_ostringstream_chain_converts(self) -> None:
        # Batch 5: TextBuilder carries the iostream formatting state, so hex in a chain rewrites.
        new, reason = conv.convert_text(
            '#include <iostream>\n#include <fstream>\n#include <sstream>\n\nint main() {\n'
            '    std::ifstream in("x", std::ios::binary);\n'
            '    std::ostringstream text;\n'
            '    text << std::hex << in.rdbuf();\n'
            '    return text.str().empty() ? 1 : 0;\n}\n')
        self.assertEqual(reason, "ok")
        self.assertIn("text << tessera::testing::hex << in.rdbuf();", new)

    def test_rdbuf_without_fstream_is_refused(self) -> None:
        new, reason = conv.convert_text(
            '#include <iostream>\n#include <sstream>\n\nstd::string read_file(std::ifstream& in) {\n'
            '    std::ostringstream text;\n'
            '    text << in.rdbuf();\n'
            '    return text.str();\n}\n')
        # The .rdbuf() element needs the file's own <fstream> include, which is absent here.
        self.assertIsNone(new)
        self.assertIn("<fstream>", reason)

    def test_namespace_scope_ostringstream_is_refused(self) -> None:
        new, reason = conv.convert_text(
            '#include <iostream>\n#include <sstream>\n\nstd::ostringstream text;\nint main() {\n'
            '    text << "x";\n    return text.str().empty() ? 1 : 0;\n}\n')
        self.assertIsNone(new)
        self.assertIn("namespace scope", reason)

    def test_var_reused_as_other_identifiers_converts(self) -> None:
        # `text`/`out` as unrelated identifiers in other functions must not refuse the file:
        # the audit is scoped to the declaration's enclosing block.
        new, reason = conv.convert_text(
            '#include <iostream>\n#include <fstream>\n#include <sstream>\n#include <string>\n\n'
            'std::string read_file(const char* path) {\n'
            '    std::ifstream in(path, std::ios::binary);\n'
            '    std::ostringstream text;\n'
            '    text << in.rdbuf();\n'
            '    return text.str();\n}\n'
            'bool contains(const std::string& text) { return text.find(\'x\') != std::string::npos; }\n')
        self.assertEqual(reason, "ok")
        self.assertIn("bool contains(const std::string& text)", new)


class GapTests(unittest.TestCase):
    def test_unused_include_is_dropped_without_adding_the_writer(self) -> None:
        new, reason = conv.convert_text('#include <iostream>\n#include <string>\n\nint main() { return 0; }\n')
        self.assertIn("unused", reason)
        self.assertNotIn("<iostream>", new)
        self.assertNotIn(conv.NEW_INCLUDE, new)

    def test_crlf_line_endings_survive_a_round_trip(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "a.cpp"
            path.write_bytes(b'#include <iostream>\r\nint main() { std::cerr << 1; }\r\n')
            new, _ = conv.convert_text(conv.read_text(path))
            conv.write_text(path, new)
            data = path.read_bytes()
            self.assertIn(b"\r\n", data)
            self.assertNotIn(b"\n", data.replace(b"\r\n", b""))

    def test_file_near_the_size_limit_is_left_alone(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "tests").mkdir()
            body = "int x;\n" * 500
            (root / "tests/big.cpp").write_text('#include <iostream>\nint main() { std::cerr << 1; }\n' + body)
            ((_, new, reason),) = conv.classify(root, conv.candidates(root))
            self.assertIsNone(new)
            self.assertIn("source limit", reason)

    def test_skip_list_keeps_a_file_unconverted_with_its_reason(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "tests").mkdir()
            (root / "tests/a.cpp").write_text('#include <iostream>\nint main() { std::cerr << 1; }\n')
            skip = root / "skip.txt"
            skip.write_text("# comment\n\ntests/a.cpp | lint finding in the original\n")
            self.assertEqual(conv.load_skip_list(skip), {Path("tests/a.cpp"): "lint finding in the original"})
            saved = conv.SKIP_LIST
            conv.SKIP_LIST = skip
            try:
                ((_, new, reason),) = conv.classify(root, conv.candidates(root))
            finally:
                conv.SKIP_LIST = saved
            self.assertIsNone(new)
            self.assertEqual(reason, "known problem: lint finding in the original")

    def test_checked_in_skip_list_paths_exist(self) -> None:
        for rel in conv.load_skip_list(conv.SKIP_LIST):
            self.assertTrue((conv.REPO / rel).is_file(), rel)

    def test_heavy_files_are_not_sampled(self) -> None:
        items = [(Path("tests/a/x.cpp"), "#include <sstream>\n", "ok"), (Path("tests/a/y.cpp"), "int x;\n", "ok")]
        self.assertEqual(conv.sample(items, 5), [Path("tests/a/y.cpp")])


class TargetSelectionTests(unittest.TestCase):
    def test_targets_of_reads_the_object_path(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            cc = root / "compile_commands.json"
            cc.write_text(
                '[{"directory": "' + root.as_posix() + '", "file": "' + (root / "tests/u/a.cpp").as_posix()
                + '", "output": "tests/u/CMakeFiles/one_tests.dir/a.cpp.o", "command": "c++"},'
                '{"directory": "/elsewhere", "file": "/elsewhere/b.cpp", "output": "x/CMakeFiles/two.dir/b.cpp.o"}]',
                encoding="utf-8")
            self.assertEqual(conv.targets_of(cc, root), {Path("tests/u/a.cpp"): "one_tests"})

    def test_whole_big_targets_come_first_then_a_spread_fill(self) -> None:
        def item(p: str) -> tuple[Path, str, str]:
            return (Path(p), "int x;\n", "ok")
        items = [item(f"tests/big/f{i}.cpp") for i in range(3)] + [item(f"tests/d{k}/s.cpp") for k in range(4)]
        target_of = {Path(f"tests/big/f{i}.cpp"): "big" for i in range(3)}
        target_of.update({Path(f"tests/d{k}/s.cpp"): f"solo{k}" for k in range(4)})
        picked = conv.select_by_target(items, 5, target_of)
        self.assertEqual(picked[:3], [Path(f"tests/big/f{i}.cpp") for i in range(3)])
        self.assertEqual(len(picked), 5)
        self.assertEqual(conv.select_by_target(items + [item("tests/win/u.cpp")], 20, target_of).count(Path("tests/win/u.cpp")), 0)
        # a target that does not fit whole is not taken as a block
        self.assertEqual(len(conv.select_by_target(items, 2, target_of)), 2)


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

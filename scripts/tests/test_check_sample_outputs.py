#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Self-tests for scripts/check_sample_outputs.py (issue #1224 item 2).

    python -B -m unittest discover -s scripts/tests -p "test_*.py" -v

The full gate needs a built tessera_codegen and the real samples (the Linux CI
lane runs it); these tests cover the deterministic halves that need no binary:
the CMake evaluator (set/list/foreach shapes the three samples use, the
unresolved-variable shapes that must stay setup errors rather than guesses),
the add-on derivation, and the diff report. A fake codegen exercises the
notes replay end to end, including the drift verdict.
"""

from __future__ import annotations

import shutil
import stat
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TESTS_DIR = Path(__file__).resolve().parent
SCRIPTS_DIR = TESTS_DIR.parent
GATE = SCRIPTS_DIR / "check_sample_outputs.py"
sys.path.insert(0, str(SCRIPTS_DIR))
import _sample_outputs_parsers as parsers  # noqa: E402


class CMakeEvaluatorTests(unittest.TestCase):
    def setUp(self) -> None:
        self._temp = tempfile.TemporaryDirectory()
        self.repo = Path(self._temp.name)

    def tearDown(self) -> None:
        self._temp.cleanup()

    def write_cmake(self, text: str) -> Path:
        path = self.repo / "CMakeLists.txt"
        path.write_text(text, encoding="utf-8")
        return path

    def test_set_list_foreach_expands(self) -> None:
        text = (
            "set(GEN dir)\n"
            "set(LIBS A B)\n"
            "set(OUT ${GEN}/x.hpp)\n"
            "foreach (c IN LISTS LIBS)\n"
            "    list(APPEND OUT ${GEN}/${c}.g.hpp)\n"
            "endforeach ()\n"
            "add_custom_command(OUTPUT ${OUT} COMMAND tool DEPENDS x)\n"
        )
        self.assertEqual(
            parsers.hand_outputs(self.write_cmake(text), {}),
            {"x.hpp", "A.g.hpp", "B.g.hpp"},
        )

    def test_multiline_set_and_output_section(self) -> None:
        text = (
            "set(OUT a.hpp\n    b.hpp)\n"
            "add_custom_command(\n"
            "    OUTPUT ${OUT}\n"
            "    COMMAND tool\n"
            "    DEPENDS x\n"
            "    VERBATIM)\n"
        )
        # COMMAND comes before the OUTPUT keywords the reader cuts at, and the
        # multi-line set must join into one command.
        self.assertEqual(parsers.hand_outputs(self.write_cmake(text), {}), {"a.hpp", "b.hpp"})

    def test_unresolved_output_variable_is_a_setup_error(self) -> None:
        # An unresolved ${...} in the file name (a component the evaluator cannot
        # see) is a setup error; an unresolved directory prefix is not, because
        # the comparison is by basename and the directory is the seeded gen dir.
        text = "add_custom_command(OUTPUT ${GENERATED_DIR}/${UNKNOWN}.hpp COMMAND t DEPENDS y)\n"
        with self.assertRaises(parsers.SetupError):
            parsers.hand_outputs(self.write_cmake(text), {"GENERATED_DIR": ["gen"]})

    def test_missing_add_custom_command_is_a_setup_error(self) -> None:
        with self.assertRaises(parsers.SetupError):
            parsers.hand_outputs(self.write_cmake("set(A x)\n"), {})

    def test_plain_value_foreach_is_skipped(self) -> None:
        text = (
            "foreach (weight Regular Bold)\n"
            "    file(COPY x DESTINATION y)\n"
            "endforeach ()\n"
            "set(OUT ok.hpp)\n"
            "add_custom_command(OUTPUT ${OUT} COMMAND t DEPENDS y)\n"
        )
        self.assertEqual(parsers.hand_outputs(self.write_cmake(text), {}), {"ok.hpp"})

    def test_unmodeled_variable_in_ignored_command_does_not_stop_the_check(self) -> None:
        text = (
            "add_subdirectory(${TESSERA_SOURCE_DIR} tessera)\n"
            "set(OUT ok.hpp)\n"
            "add_custom_command(OUTPUT ${OUT} COMMAND t DEPENDS y)\n"
        )
        self.assertEqual(parsers.hand_outputs(self.write_cmake(text), {}), {"ok.hpp"})

    def test_addon_outputs_from_manifest(self) -> None:
        project = self.repo / "app"
        (project / "packages" / "ui").mkdir(parents=True)
        (project / "tessera.json").write_text(
            '{"packages": [{"name": "ui", "root": "packages/ui"}]}', encoding="utf-8"
        )
        (project / "packages" / "ui" / "tessera-package.json").write_text(
            '{"contributes": {"stylesheets": ["a.css"], "shaders": "s.json"}}',
            encoding="utf-8",
        )
        self.assertEqual(
            parsers.addon_outputs(project, "demo"),
            {"demo_add_on_stylesheets.hpp", "demo_add_on_shaders.hpp"},
        )

    def test_addon_outputs_empty_without_contributes(self) -> None:
        project = self.repo / "app"
        (project / "packages" / "ui").mkdir(parents=True)
        (project / "tessera.json").write_text(
            '{"packages": [{"name": "ui", "root": "packages/ui"}]}', encoding="utf-8"
        )
        (project / "packages" / "ui" / "tessera-package.json").write_text(
            '{"name": "ui"}', encoding="utf-8"
        )
        self.assertEqual(parsers.addon_outputs(project, "demo"), set())


FAKE_CODEGEN = """#!/usr/bin/env python3
import sys
from pathlib import Path

args = sys.argv[1:]
out_dir = Path(args[args.index("--out") + 1])
list_path = Path(args[args.index("--list-outputs") + 1])
written = []
for name in ("App.g.hpp", "notes_types.hpp"):
    (out_dir / name).write_text("// fake\\n")
    written.append(str(out_dir / name))
for name in ("src/App.hpp", "src/App.cpp"):
    pass
list_path.write_text("\\n".join(sorted(written)) + "\\n")
"""


class FakeCodegenNotesTests(unittest.TestCase):
    """The notes replay against a fake CLI: drift is reported, sync passes."""

    def setUp(self) -> None:
        self._temp = tempfile.TemporaryDirectory()
        self.repo = Path(self._temp.name) / "repo"
        # The check reads samples/ and packages/ relative to its own tree
        # (REPO_ROOT is scripts/..), so build a minimal tree around the gate.
        (self.repo / "scripts").mkdir(parents=True)
        shutil.copy2(GATE, self.repo / "scripts" / GATE.name)
        shutil.copy2(
            SCRIPTS_DIR / "_sample_outputs_parsers.py",
            self.repo / "scripts" / "_sample_outputs_parsers.py",
        )
        self._tree(self.repo)
        self.fake = self.repo / "fake_codegen"
        self.fake.write_text(FAKE_CODEGEN, encoding="utf-8")
        self.fake.chmod(self.fake.stat().st_mode | stat.S_IEXEC)

    def tearDown(self) -> None:
        self._temp.cleanup()

    def _tree(self, repo: Path) -> None:
        notes = repo / "samples" / "notes"
        (notes / "ui").mkdir(parents=True)
        (notes / "src").mkdir(parents=True)
        (notes / "ui" / "App.tsx").write_text("export const App = 1;\n", encoding="utf-8")
        (notes / "src" / "App.hpp").write_text("", encoding="utf-8")
        (notes / "src" / "App.cpp").write_text("", encoding="utf-8")
        (notes / "tessera.json").write_text(
            '{"packages": [{"name": "tessera-ui", "root": "packages/tessera-ui"}]}',
            encoding="utf-8",
        )
        (notes / "CMakeLists.txt").write_text(
            "set(NOTES_LIBRARY_COMPONENTS)\n"
            "set(NOTES_COMPONENTS App)\n"
            "set(GENERATED_OUTPUTS gen/App.g.hpp gen/notes_types.hpp)\n"
            "add_custom_command(OUTPUT ${GENERATED_OUTPUTS} COMMAND t DEPENDS y)\n",
            encoding="utf-8",
        )
        ui = repo / "packages" / "tessera-ui"
        ui.mkdir(parents=True)
        (ui / "tessera-package.json").write_text('{"name": "tessera-ui"}', encoding="utf-8")

    def run_gate(self, *args: str) -> subprocess.CompletedProcess:
        return subprocess.run(
            [sys.executable, "-B", str(self.repo / "scripts" / GATE.name), *args],
            cwd=str(self.repo),
            capture_output=True,
            text=True,
            encoding="utf-8",
        )

    def test_in_sync_passes(self) -> None:
        result = self.run_gate("--codegen", str(self.fake), "--only", "notes")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("ok", result.stdout)

    def test_drift_fails_with_names(self) -> None:
        cmake = self.repo / "samples" / "notes" / "CMakeLists.txt"
        cmake.write_text(
            cmake.read_text(encoding="utf-8").replace("gen/notes_types.hpp", "gen/stale.hpp"),
            encoding="utf-8",
        )
        result = self.run_gate("--codegen", str(self.fake), "--only", "notes")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("notes_types.hpp", result.stdout)
        self.assertIn("stale.hpp", result.stdout)

    def test_missing_binary_is_setup_error(self) -> None:
        result = self.run_gate("--codegen", str(self.repo / "nope"), "--only", "notes")
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()

#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Sample output-list drift gate (issue #1224 item 2).

A CMake custom command must name its outputs at configure time, before the codegen CLI
exists, so samples/notes, samples/guibench and samples/gallery keep their output lists by
hand. When an import is added, the list goes stale silently: the build still works (the
command runs, its declared outputs are a subset of what it writes) but a missing output
means incremental builds can race or skip regeneration.

`tessera_codegen --list-outputs` writes the real generated-file list after a successful
run. This check replays each sample's codegen invocation in a scratch copy (with the same
argument shape its CMakeLists.txt uses, plus --list-outputs) and compares:

* the hand-kept OUTPUT list, expanded from the sample's CMake by the small evaluator
  below (set/list/foreach over the shapes those three files use), against
* `--list-outputs` (generated files in --out) plus the scaffolded developer files the
  command also writes there (X.hpp/X.cpp for every component when there is no --dev-dir,
  as in gallery; for notes/guibench the library components' scaffolds in --out).

Add-on headers (`<ns>_add_on_*.hpp` from cmake/TesseraAddOns.cmake) are part of the OUTPUT
list too but are not written by tessera_codegen itself; they are derived from the
tessera-ui package manifest, which contributes nothing today, so they expand to empty
here. If a package gains add-on stylesheets/shaders, extend `_addon_outputs` below.

Usage:
  python -B scripts/check_sample_outputs.py --codegen build/dev/src/compiler/codegen/tessera_codegen
  python -B scripts/check_sample_outputs.py            # find a built tessera_codegen under build/

Exit codes: 0 in sync, 1 drift (or a codegen run failed), 2 setup (no binary, a sample
CMake shape this evaluator does not understand, an unstageable input).
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Set, Tuple

SCRIPTS_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPTS_DIR.parent

# The CMake-parsing half lives in a sibling module (the file-size rules split
# check scripts the same way check_preview_budget.py splits its ratchet);
# `scripts/` is not on sys.path when run as `python -B scripts/<name>.py`.
sys.path.insert(0, str(SCRIPTS_DIR))
import _sample_outputs_parsers as _parsers  # noqa: E402

SetupError = _parsers.SetupError
evaluate_cmake = _parsers.evaluate_cmake


def _list_basenames(path: Path) -> Set[str]:
    return {Path(line.strip()).name for line in path.read_text(encoding="utf-8").splitlines() if line.strip()}


def _run_codegen(args: List[str], cwd: Path) -> Tuple[int, str]:
    try:
        result = subprocess.run(args, cwd=str(cwd), capture_output=True, text=True, encoding="utf-8")
    except OSError as error:
        raise SetupError("cannot run {}: {}".format(args[0], error)) from error
    return result.returncode, (result.stdout or "") + (result.stderr or "")


def _diff(label: str, actual: Set[str], hand: Set[str]) -> List[str]:
    lines: List[str] = []
    missing = sorted(actual - hand)
    extra = sorted(hand - actual)
    if missing:
        lines.append("  {}: written by tessera_codegen but not in the hand list ({}):".format(label, len(missing)))
        lines.extend("    + " + name for name in missing)
    if extra:
        lines.append("  {}: in the hand list but not written ({}):".format(label, len(extra)))
        lines.extend("    - " + name for name in extra)
    if lines:
        lines.append(
            "  fix: update the component/output lists in the sample CMakeLists.txt to match"
        )
    return lines


# ---------------------------------------------------------------------------
# Per-sample staged replays. Each stages a scratch copy exactly the way its
# CMakeLists.txt does (packages/ staging, guibench's variant copy, gallery's
# generated/src copies), then runs the same codegen arguments as the custom
# command, plus --list-outputs.
# ---------------------------------------------------------------------------


def _stage_packages(project: Path) -> None:
    """notes/guibench do `file(COPY packages/tessera-ui DESTINATION .../packages)`."""
    destination = project / "packages" / "tessera-ui"
    source = REPO_ROOT / "packages" / "tessera-ui"
    if not source.is_dir():
        raise SetupError("missing package source {}".format(source))
    shutil.copytree(source, destination)


def _check_notes(cli: Path, scratch: Path) -> List[str]:
    sample = REPO_ROOT / "samples" / "notes"
    project = scratch / "notes"
    shutil.copytree(sample, project, ignore=shutil.ignore_patterns("packages", "build"))
    _stage_packages(project)
    gen = scratch / "gen"
    gen.mkdir()
    list_path = scratch / "outputs.txt"
    code, output = _run_codegen(
        [
            str(cli), "--write", "--out", str(gen), "--dev-dir", str(project / "src"),
            "--namespace", "notes", "--root", str(project), str(project / "ui" / "App.tsx"),
            "--list-outputs", str(list_path),
        ],
        project,
    )
    if code != 0:
        return ["  notes: tessera_codegen failed (exit {}):\n{}".format(code, output)]
    generated = _list_basenames(list_path)
    variables, _ = evaluate_cmake(
        (sample / "CMakeLists.txt").read_text(encoding="utf-8"), "samples/notes/CMakeLists.txt"
    )
    # Library components live under a package root, so their X.hpp/X.cpp scaffolds
    # stay in --out (handle_developer_files routes package components there); the
    # project's own components scaffold into src/ (--dev-dir) and are inputs, not
    # outputs. The hand list must therefore carry generated + library scaffolds.
    library = set(variables.get("NOTES_LIBRARY_COMPONENTS", []))
    scaffolded = {
        "{}.{}".format(name, suffix)
        for name in library
        for suffix in ("hpp", "cpp")
        if "{}.g.hpp".format(name) in generated
    }
    actual = generated | scaffolded | _parsers.addon_outputs(project, "notes")
    lines: List[str] = []
    missing_dev = [
        "{}.{}".format(name, suffix)
        for name in variables.get("NOTES_COMPONENTS", [])
        for suffix in ("hpp", "cpp")
        if not (project / "src" / "{}.{}".format(name, suffix)).is_file()
    ]
    if missing_dev:
        lines.append("  notes: developer files missing from src/ ({}):".format(len(missing_dev)))
        lines.extend("    + " + name for name in sorted(missing_dev))
    hand = _parsers.hand_outputs(sample / "CMakeLists.txt", {"GENERATED_DIR": ["gen"]})
    lines.extend(_diff("notes (generated + library scaffolds)", actual, hand))
    return lines


def _check_guibench(cli: Path, scratch: Path) -> List[str]:
    sample = REPO_ROOT / "samples" / "guibench"
    project = scratch / "guibench"
    # "variant" is what a configure in this source tree (the framework build does one) staged.
    shutil.copytree(
        sample, project, ignore=shutil.ignore_patterns("packages", "build", "assets", "variant")
    )
    _stage_packages(project)
    variant = project / "ui" / "variant"
    shutil.copytree(project / "ui" / "variants" / "nested", variant)
    gen = scratch / "gen"
    gen.mkdir()
    list_path = scratch / "outputs.txt"
    code, output = _run_codegen(
        [
            str(cli), "--write", "--out", str(gen), "--dev-dir", str(project / "src"),
            "--namespace", "guibench", "--root", str(project), str(project / "ui" / "App.tsx"),
            "--list-outputs", str(list_path),
        ],
        project,
    )
    if code != 0:
        return ["  guibench: tessera_codegen failed (exit {}):\n{}".format(code, output)]
    generated = _list_basenames(list_path)
    variables, _ = evaluate_cmake(
        (sample / "CMakeLists.txt").read_text(encoding="utf-8"), "samples/guibench/CMakeLists.txt"
    )
    library = set(variables.get("GUIBENCH_LIBRARY_COMPONENTS", []))
    scaffolded = {
        "{}.{}".format(name, suffix)
        for name in library
        for suffix in ("hpp", "cpp")
        if "{}.g.hpp".format(name) in generated
    }
    actual = generated | scaffolded | _parsers.addon_outputs(project, "guibench")
    lines: List[str] = []
    missing_dev = [
        "{}.{}".format(name, suffix)
        for name in variables.get("GUIBENCH_COMPONENTS", [])
        for suffix in ("hpp", "cpp")
        if not (project / "src" / "{}.{}".format(name, suffix)).is_file()
    ]
    if missing_dev:
        lines.append("  guibench: developer files missing from src/ ({}):".format(len(missing_dev)))
        lines.extend("    + " + name for name in sorted(missing_dev))
    hand = _parsers.hand_outputs(sample / "CMakeLists.txt", {"GENERATED_DIR": ["gen"]})
    # The nested variant's MessageCard/OrderLine are fused away (no generated base),
    # so scope the generated comparison to the nested variant's actual run above.
    lines.extend(_diff("guibench (nested variant, generated)", actual, hand))
    return lines


def _gallery_inputs(cmake_text: str) -> Tuple[List[str], List[str]]:
    """(explicit staged input relpaths, widget names) from the gallery CMakeLists."""
    variables, rest = evaluate_cmake(
        cmake_text, "samples/gallery/CMakeLists.txt", stop_at="add_custom_command"
    )
    # The codegen invocation is the last COMMAND in the custom command; take every
    # ${_gallery_gen}/src/<rel>.tsx token after --namespace.
    joined = " ".join(rest)
    tail = joined[joined.index("--namespace gallery") :]
    explicit = re.findall(r"\$\{_gallery_gen\}/src/([A-Za-z0-9_./-]+?\.tsx)", tail)
    # The catalogue pages reach the command through a list, not one token each.
    explicit += ["{}.tsx".format(name) for name in variables.get("_gallery_catalogue_page_names", [])]
    return explicit, variables.get("_gallery_widget_names", [])


def _stage_gallery(scratch: Path, explicit: Sequence[str], widget_names: Sequence[str]) -> Tuple[Path, Path]:
    """Mirror gallery's custom-command copies into <scratch>/gen/src; return (gen, stage)."""
    gallery = REPO_ROOT / "samples" / "gallery"
    packages = REPO_ROOT / "packages" / "tessera-ui"
    gen = scratch / "gen"
    stage = gen / "src"
    (stage / "icons").mkdir(parents=True)
    (stage / "primitives").mkdir(parents=True)

    def copy_one(source: Path, relative: str) -> None:
        target = stage / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, target)

    # Named copies, in the CMake's own order (later copies overwrite by design; the
    # widget copy_if_different set is staged last below).
    for source, relative in [
        (packages / "Button.tsx", "Button.tsx"),
        (gallery / "Gallery.tsx", "Gallery.tsx"),
        (packages / "SafeArea.tsx", "SafeArea.tsx"),
        (gallery / "SafeAreaPage.tsx", "SafeAreaPage.tsx"),
        (gallery / "FormPage.tsx", "FormPage.tsx"),
        (gallery / "form.module.css", "form.module.css"),
        (gallery / "DashPage.tsx", "DashPage.tsx"),
        (gallery / "SwatchPage.tsx", "SwatchPage.tsx"),
        (gallery / "MaterialPage.tsx", "MaterialPage.tsx"),
        (gallery / "HotkeysPage.tsx", "HotkeysPage.tsx"),
        (packages / "Icon.tsx", "Icon.tsx"),
        (packages / "icons" / "IconGlyph.tsx", "icons/IconGlyph.tsx"),
        (packages / "icons" / "AnimatedIconGlyph.tsx", "icons/AnimatedIconGlyph.tsx"),
        (gallery / "IconsPage.tsx", "IconsPage.tsx"),
        (gallery / "ListsPage.tsx", "ListsPage.tsx"),
        (gallery / "ControlsPage.tsx", "ControlsPage.tsx"),
        (gallery / "InstrumentPage.tsx", "InstrumentPage.tsx"),
        (gallery / "InstrumentInputPanels.tsx", "InstrumentInputPanels.tsx"),
        (gallery / "InstrumentPartsPanel.tsx", "InstrumentPartsPanel.tsx"),
        (gallery / "InstrumentTokenPanel.tsx", "InstrumentTokenPanel.tsx"),
        (gallery / "TablesPage.tsx", "TablesPage.tsx"),
        (gallery / "WidgetsPage.tsx", "WidgetsPage.tsx"),
        (gallery / "InputsPage.tsx", "InputsPage.tsx"),
        (REPO_ROOT / "samples" / "settings" / "SettingsPage.tsx", "SettingsPage.tsx"),
        (gallery / "DisplayPage.tsx", "DisplayPage.tsx"),
        (gallery / "WaveAPage.tsx", "WaveAPage.tsx"),
        (gallery / "WaveCPage.tsx", "WaveCPage.tsx"),
        (gallery / "WaveDPage.tsx", "WaveDPage.tsx"),
        (gallery / "WaveEPage.tsx", "WaveEPage.tsx"),
        (gallery / "DataGridPage.tsx", "DataGridPage.tsx"),
        (gallery / "DataGridDemoRow.tsx", "DataGridDemoRow.tsx"),
        (gallery / "DataGridEditRow.tsx", "DataGridEditRow.tsx"),
        (gallery / "ChartsPage.tsx", "ChartsPage.tsx"),
        (gallery / "ChartOptionsPage.tsx", "ChartOptionsPage.tsx"),
        (gallery / "ChartMapsPage.tsx", "ChartMapsPage.tsx"),
        (gallery / "FoundationsPage.tsx", "FoundationsPage.tsx"),
        (packages / "primitives" / "Progress.tsx", "primitives/Progress.tsx"),
        (packages / "primitives" / "Slider.tsx", "primitives/Slider.tsx"),
        (gallery / "TagsPage.tsx", "TagsPage.tsx"),
        (gallery / "DialogPage.tsx", "DialogPage.tsx"),
    ]:
        if not source.is_file():
            raise SetupError("gallery staging source missing: {}".format(source))
        copy_one(source, relative)

    # Group variables: copy_if_different of whole groups into gen/src (flat).
    def filenames(variable: str) -> List[str]:
        text = (gallery / "CMakeLists.txt").read_text(encoding="utf-8")
        variables, _ = evaluate_cmake(text, "samples/gallery/CMakeLists.txt")
        return [Path(value).name for value in variables.get(variable, [])]

    for name in filenames("_gallery_catalogue_pages"):
        copy_one(gallery / name, name)

    for group in (
        "_gallery_controls", "_gallery_tags", "_gallery_display",
        "_gallery_charts", "_gallery_foundations",
    ):
        for name in filenames(group):
            copy_one(packages / name, name)
    for name in widget_names:
        copy_one(packages / "{}.tsx".format(name), "{}.tsx".format(name))
    return gen, stage


def _check_gallery(cli: Path, scratch: Path) -> List[str]:
    sample = REPO_ROOT / "samples" / "gallery"
    cmake_text = (sample / "CMakeLists.txt").read_text(encoding="utf-8")
    explicit, widget_names = _gallery_inputs(cmake_text)
    if not widget_names:
        raise SetupError("samples/gallery/CMakeLists.txt: no _gallery_widget_names found")
    gen, stage = _stage_gallery(scratch, explicit, widget_names)
    inputs: List[str] = []
    seen: Set[str] = set()
    for relative in list(explicit) + ["{}.tsx".format(name) for name in widget_names]:
        if relative not in seen:
            seen.add(relative)
            inputs.append(str(stage / relative))
    missing_inputs = [path for path in inputs if not Path(path).is_file()]
    if missing_inputs:
        raise SetupError(
            "gallery staged inputs missing (staging incomplete?): {}".format(
                ", ".join(sorted(missing_inputs))
            )
        )
    list_path = scratch / "outputs.txt"
    code, output = _run_codegen(
        [
            str(cli), "--write", "--out", str(gen), "--namespace", "gallery",
            "--salt", "gallery", "--root", str(stage), *inputs,
            "--list-outputs", str(list_path),
        ],
        REPO_ROOT,
    )
    if code != 0:
        return ["  gallery: tessera_codegen failed (exit {}):\n{}".format(code, output)]
    generated = _list_basenames(list_path)
    # No --dev-dir: every component also gets its scaffolded X.hpp/X.cpp in --out,
    # which the hand list carries too. The CLI writes both halves; compare the union.
    # Only a `<Component>.g.hpp` has scaffolds; a generated non-component file
    # (gallery_types.hpp etc.) must not invent one.
    components = {
        name[: -len(".g.hpp")] for name in generated if name.endswith(".g.hpp")
    }
    scaffolded = {
        "{}.{}".format(stem, suffix)
        for stem in components
        for suffix in ("hpp", "cpp")
    } - generated
    actual = generated | scaffolded | _parsers.addon_outputs(REPO_ROOT / "samples" / "gallery", "gallery")
    seeded = {"_gallery_gen": ["gen"], "PROJECT_SOURCE_DIR": [str(REPO_ROOT)]}
    hand = _parsers.hand_outputs(sample / "CMakeLists.txt", seeded)
    lines = _diff("gallery (generated + scaffolded)", actual, hand)
    # Every hand entry must be a file the run actually wrote (catches renamed components).
    on_disk = {path.name for path in gen.iterdir() if path.is_file()}
    stale = sorted(hand - on_disk - actual)
    if stale:
        lines.append("  gallery: hand entries never written ({})".format(len(stale)))
        lines.extend("    - " + name for name in stale)
        lines.append("  fix: update the output lists in samples/gallery/CMakeLists.txt")
    return lines


def find_codegen(explicit: Optional[str]) -> Path:
    if explicit:
        candidate = Path(explicit)
        if candidate.is_file():
            return candidate.resolve()
        raise SetupError("tessera_codegen not found at {}".format(candidate))
    env = os.environ.get("TESSERA_CODEGEN")
    if env and Path(env).is_file():
        return Path(env).resolve()
    build = REPO_ROOT / "build"
    found = sorted(build.rglob("tessera_codegen")) if build.is_dir() else []
    found = [path for path in found if ".dSYM" not in str(path)]
    if not found:
        raise SetupError(
            "no built tessera_codegen under build/; build target tessera_codegen_cli "
            "first or pass --codegen PATH"
        )
    return found[0].resolve()


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument(
        "--codegen", default=None,
        help="path to a built tessera_codegen binary (default: $TESSERA_CODEGEN, else the first under build/)",
    )
    parser.add_argument(
        "--only", default=None, metavar="NAMES",
        help="comma-separated sample names to check (notes,guibench,gallery)",
    )
    args = parser.parse_args(argv)

    try:
        cli = find_codegen(args.codegen)
    except SetupError as error:
        print("SETUP ERROR: {}".format(error), file=sys.stderr)
        return 2

    checks = {
        "notes": _check_notes,
        "guibench": _check_guibench,
        "gallery": _check_gallery,
    }
    wanted = list(checks)
    if args.only:
        wanted = [name.strip() for name in args.only.split(",") if name.strip()]
        unknown = [name for name in wanted if name not in checks]
        if unknown:
            print(
                "SETUP ERROR: unknown sample(s): {}".format(", ".join(sorted(unknown))),
                file=sys.stderr,
            )
            return 2

    failures: List[str] = []
    counts: Dict[str, int] = {}
    try:
        for name in wanted:
            with tempfile.TemporaryDirectory(prefix="tessera-sample-outputs-") as temporary:
                scratch = Path(temporary)
                lines = checks[name](cli, scratch)
            if lines:
                failures.append("sample-outputs: {} drifted from --list-outputs:".format(name))
                failures.extend(lines)
                counts[name] = 1
            else:
                counts[name] = 0
    except SetupError as error:
        print("SETUP ERROR: {}".format(error), file=sys.stderr)
        return 2

    if failures:
        print("\n".join(failures))
        print("sample-outputs: FAIL ({} sample(s) drifted)".format(sum(counts.values())))
        return 1
    checked = ", ".join(name for name in wanted)
    print("sample-outputs: ok ({}) hand-kept lists match --list-outputs".format(checked))
    return 0


if __name__ == "__main__":
    sys.exit(main())

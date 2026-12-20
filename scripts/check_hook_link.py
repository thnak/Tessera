#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Engine link audit (issue #1559, docs/design/hook-cost-ledger.md section 4).

Inspects the defined symbols of three built probes with `nm`:

  hook_link_plain_probe   a generated component with no hook, linked against the scene engine only.
                          It must define no `tessera::ui::behavior::` symbol at all.
  hook_link_press_probe   a generated component calling `usePressFeedback`, linked against the
                          scene and behavior engines. It must define the press_feedback factory and
                          class, and no other behavior's factory, no `create_behavior` and no
                          `tessera::ui::behavior::registry`: generated code attaches through the
                          per-behavior factory, so the registry and the other behavior translation
                          units are not extracted from the static archive.
  hook_link_app_probe     the no-hook component inside a real `AppHost`, linked against the same
                          archives a window app links (`tessera_app`, `tessera_behavior`, the app
                          framework's core and net/query modules). No hook engine object may be
                          extracted: no behavior symbol, no `MutationPort`, no `QueryClient` and no
                          mutation core. When the link map is available the failing object is named.

The manifest (src/compiler/analyzer/hooks-manifest.json) is the list of behaviors checked, so a new
behavior is covered without editing this script. `--coverage` (no build) checks that every behavior
still has its engine source and that the app probe keeps linking the archives the audit is about.

Usage:
    python -B scripts/check_hook_link.py --coverage
    python -B scripts/check_hook_link.py --check --build-dir build/dev --nm /usr/bin/nm \
        --map build/dev/tests/benchmarks/memory/hook_link_app.map \
        --press-map build/dev/tests/benchmarks/memory/hook_link_press.map

The press map is the positive control: the audit must find exactly press_feedback's object and the
shared Instance attach holder there, so an empty app map cannot pass for the wrong reason.

Exit codes: 0 ok, 1 a violation, 2 usage error or a missing input.
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MANIFEST = ROOT / "src" / "compiler" / "analyzer" / "hooks-manifest.json"
PROBE_CMAKE = ROOT / "tests" / "benchmarks" / "memory" / "CMakeLists.txt"
PROBES = {
    "plain": ("tests/benchmarks/memory/hook_link_plain_probe",
              "tests/benchmarks/memory/Release/hook_link_plain_probe.exe"),
    "press": ("tests/benchmarks/memory/hook_link_press_probe",
              "tests/benchmarks/memory/Release/hook_link_press_probe.exe"),
    "app": ("tests/benchmarks/memory/hook_link_app_probe",
            "tests/benchmarks/memory/Release/hook_link_app_probe.exe"),
}
EXPECTED = "press_feedback"

# The engine objects that pay for a hook no component uses. A behavior is one translation unit
# (`<behavior>.cpp`) plus the name registry and its named-attach path; the mutation port and query
# layer are the `useMutation`/`useResource` engines. The audit fails when one is extracted into a
# hook-free app binary, and the link map names the archive member. The archive is part of the match:
# `src/element/registry.cpp` is a different library and a valid app object.
BEHAVIOR_ARCHIVE = "libtessera_behavior.a"
NET_ARCHIVE = "libtessera_appfw_net.a"
FIXED_BEHAVIOR_OBJECTS = ("registry.cpp.o", "instance.cpp.o", "instance_named.cpp.o")
QUERY_OBJECTS = ("query_client.cpp.o", "query_mutation.cpp.o", "query_mutation_port.cpp.o")
# Symbol prefixes and the object that owns them, for a stripped or map-less binary.
APP_FORBIDDEN_SYMBOLS = (
    ("tessera::ui::behavior::", "the behavior engine"),
    ("tessera::appfw::MutationPort::", "query_mutation_port.cpp"),
    ("tessera::appfw::QueryClient::", "query_client.cpp"),
    ("tessera::appfw::detail::MutationCore", "query_mutation.cpp"),
)


def behavior_names() -> list[str]:
    data = json.loads(MANIFEST.read_text(encoding="utf-8"))
    return sorted(
        hook["lowering"]["behavior"]
        for hook in data["hooks"]
        if hook.get("lowering", {}).get("kind") == "behavior"
    )


def find_probe(build_dir: Path, key: str) -> Path | None:
    for candidate in PROBES[key]:
        path = build_dir / candidate
        if path.exists():
            return path
    return None


def symbols(nm: str, binary: Path) -> tuple[list[str], str | None]:
    result = subprocess.run(
        [nm, "-C", "--defined-only", str(binary)],
        capture_output=True,
        text=True,
        check=False,
    )
    if result.returncode != 0:
        return [], f"nm failed on {binary.name} ({result.returncode}): {result.stderr.strip()}"
    lines = []
    for line in result.stdout.splitlines():
        # Keep only the symbol column: "<address> <type> <name>" or "<type> <name>".
        parts = line.split(None, 2 if line.split() and len(line.split()[0]) > 1 else 1)
        if parts:
            lines.append(parts[-1])
    return lines, None


def check_plain(lines: list[str]) -> list[str]:
    errors: list[str] = []
    if not any("tessera::ui::Node::" in line for line in lines):
        errors.append("plain probe: no scene symbol found; the symbol table looks stripped")
    leaked = [line for line in lines if "tessera::ui::behavior::" in line]
    if leaked:
        errors.append(
            "plain probe: a component with no hook links behavior symbols: " + leaked[0]
        )
    return errors


def check_press(lines: list[str], behaviors: list[str], map_text: str | None) -> list[str]:
    errors: list[str] = []
    if not any("tessera::ui::Node::" in line for line in lines):
        errors.append("press probe: no scene symbol found; the symbol table looks stripped")
    if not any("tessera::ui::behavior::PressFeedback::" in line for line in lines):
        errors.append("press probe: the press_feedback behavior class is not defined")
    present_factories = [
        name
        for name in behaviors
        if any(f"create_{name}(" in line for line in lines)
    ]
    if present_factories != [EXPECTED]:
        errors.append(
            "press probe: expected exactly the press_feedback factory, found "
            + (", ".join(present_factories) if present_factories else "none")
        )
    if any("create_behavior(" in line for line in lines):
        errors.append("press probe: links create_behavior (the name registry), not the factory")
    if any("tessera::ui::behavior::registry(" in line for line in lines):
        errors.append("press probe: links tessera::ui::behavior::registry()")
    if any("Instance::attach(std::basic_string_view" in line for line in lines):
        errors.append("press probe: links the string-view attach overload")
    if any("Instance::attach_untargeted(std::basic_string_view" in line for line in lines):
        errors.append("press probe: links the string-view attach_untargeted overload")
    # Positive control for the map parser and the app audit: the object detector must see the one
    # behavior this probe uses (plus the shared Instance attach holder), and no other behavior or
    # the name registry. Without this, an empty app map could pass for the wrong reason.
    if map_text is not None:
        expected = {f"{BEHAVIOR_ARCHIVE}({EXPECTED}.cpp.o)",
                    f"{BEHAVIOR_ARCHIVE}(instance.cpp.o)"}
        hits = set(hook_engine_objects(map_text, behaviors))
        if hits != expected:
            errors.append(
                "press probe: expected exactly " + ", ".join(sorted(expected)) +
                " in the link map, found " + (", ".join(sorted(hits)) if hits else "none"))
    return errors


def hook_engine_objects(map_text: str, behaviors: list[str]) -> list[str]:
    """The hook engine archive members the link map names, archive-qualified.

    A behavior member is looked up in `libtessera_behavior.a` only, so `src/element/registry.cpp`
    (a different `registry.cpp.o` an app legitimately links) cannot be mistaken for the behavior
    name registry. The query layer is looked up in `libtessera_appfw_net.a`.
    """
    found: list[str] = []
    groups = (
        (BEHAVIOR_ARCHIVE, [f"{behavior}.cpp.o" for behavior in behaviors] +
         list(FIXED_BEHAVIOR_OBJECTS)),
        (NET_ARCHIVE, list(QUERY_OBJECTS)),
    )
    for archive, members in groups:
        for member in members:
            if f"{archive}({member})" in map_text:
                found.append(f"{archive}({member})")
    return found


def check_app(lines: list[str], map_text: str | None, behaviors: list[str]) -> list[str]:
    errors: list[str] = []
    # A positive control: the app itself is linked, so an empty symbol table cannot pass.
    if not any("tessera::app::AppHost::" in line for line in lines):
        errors.append("app probe: no AppHost symbol found; the binary is not the app-level audit")
    if not any("tessera::ui::Node::" in line for line in lines):
        errors.append("app probe: no scene symbol found; the symbol table looks stripped")
    if map_text is not None:
        for name in hook_engine_objects(map_text, behaviors):
            errors.append(f"app probe: unused hook engine object {name} is linked into a hook-free app")
    # The symbol check stays even with a map: a static registrar can extract an object whose only
    # defined symbols are local, and a map is not produced on every lane.
    for prefix, owner in APP_FORBIDDEN_SYMBOLS:
        for line in lines:
            if prefix in line:
                errors.append(f"app probe: links {owner} symbol {line}")
                break
    return errors


def coverage(behaviors: list[str]) -> list[str]:
    """Static half, no build: the audit's fixture side has not drifted.

    A new behavior must have its engine source and public header, and the app probe must keep
    linking the archives whose extraction the audit forbids. This runs in `scripts/gates.py`, which
    has no build tree; the built half is the CTest `hook_link`.
    """
    errors: list[str] = []
    if len(behaviors) < 10:
        errors.append("could not read the behavior set from hooks-manifest.json")
    for behavior in behaviors:
        source = ROOT / "src" / "ui" / "behavior" / f"{behavior}.cpp"
        header = ROOT / "include" / "tessera" / "ui" / "behavior" / f"{behavior}.hpp"
        if not source.exists():
            errors.append(f"behavior {behavior}: engine source {source.relative_to(ROOT)} is missing")
        if not header.exists():
            errors.append(f"behavior {behavior}: public header {header.relative_to(ROOT)} is missing")
    for relative in ("src/ui/behavior/registry.cpp", "src/ui/behavior/instance_named.cpp",
                     "src/appfw/query_client.cpp", "src/appfw/query_mutation.cpp",
                     "src/appfw/query_mutation_port.cpp"):
        if not (ROOT / relative).exists():
            errors.append(f"hook engine object source {relative} is missing; update the audit's object list")
    if PROBE_CMAKE.exists():
        cmake = PROBE_CMAKE.read_text(encoding="utf-8")
        for needle in ("hook_link_app_probe", "tessera_behavior", "tessera_appfw_net", "hook_link_app.map"):
            if needle not in cmake:
                errors.append(f"hook_link_app_probe no longer links/names `{needle}` in tests/benchmarks/memory/CMakeLists.txt")
    else:
        errors.append("tests/benchmarks/memory/CMakeLists.txt is missing")
    return errors


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--coverage", action="store_true")
    parser.add_argument("--build-dir", default="build/dev")
    parser.add_argument("--nm", default="nm")
    parser.add_argument("--map", default="")
    parser.add_argument("--press-map", default="")
    args = parser.parse_args()
    if not (args.check or args.coverage):
        parser.error("choose --check or --coverage")
    if not MANIFEST.exists():
        print(f"missing {MANIFEST}", file=sys.stderr)
        return 2
    errors: list[str] = []
    behaviors = behavior_names()
    if args.coverage:
        errors += coverage(behaviors)
    if args.check:
        build_dir = Path(args.build_dir)
        for key in ("plain", "press", "app"):
            probe = find_probe(build_dir, key)
            if probe is None:
                print(f"hook_link_{key}_probe is not built under {build_dir}", file=sys.stderr)
                return 2
            lines, error = symbols(args.nm, probe)
            if error:
                errors.append(error)
            elif key == "plain":
                errors += check_plain(lines)
            elif key == "press":
                press_map = Path(args.press_map)
                press_text = press_map.read_text(encoding="utf-8", errors="replace") \
                    if args.press_map and press_map.exists() else None
                if args.press_map and press_text is None:
                    errors.append(f"press probe: the link map {press_map} is missing")
                errors += check_press(lines, behaviors, press_text)
            else:
                map_path = Path(args.map)
                map_text = map_path.read_text(encoding="utf-8", errors="replace") \
                    if map_path.exists() else None
                if map_text is None:
                    errors.append(f"app probe: the link map {map_path} is missing")
                errors += check_app(lines, map_text, behaviors)
    for message in errors:
        print("hook-link:", message)
    if not errors:
        print("hook-link: ok")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())

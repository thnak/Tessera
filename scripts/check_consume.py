#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Local consumer proof for issue #1846: installed CMake package + FetchContent.

Builds and installs a GPU-free Tessera SDK from this checkout into a scratch prefix, validates the
installed layout (config, targets, headers, host tools, packages, license/notice bundle), then
builds and runs the minimal external app (`tests/consume/minimal`) twice:

* installed package: `find_package(Tessera CONFIG REQUIRED COMPONENTS ...)` via CMAKE_PREFIX_PATH;
* FetchContent: `FetchContent_MakeAvailable(Tessera)` from `-DTESSERA_SOURCE_DIR`, with the
  subproject defaults asserted OFF (tests/tools/PoCs/gallery/install).

It also parses the vcpkg port and Conan recipe metadata (JSON/AST only; real vcpkg/Conan runs live
in CI when those tools are installed).

Usage:
  python -B scripts/check_consume.py [--source PATH] [--work-root PATH] [--jobs N] [--keep]

Exit codes: 0 pass, 1 a build/layout/run check failed, 2 setup/usage.
Stdlib only, deterministic, cross-platform command forms (Ninja or the default generator).
"""

from __future__ import annotations

import argparse
import ast
import json
import shutil
import subprocess
import sys
from pathlib import Path
from typing import List, Optional, Sequence

SCRIPTS_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPTS_DIR.parent


class CheckError(Exception):
    """A failed proof step."""


def run(command: Sequence[str], cwd: Optional[Path] = None, timeout: Optional[int] = None) -> str:
    printable = " ".join(str(part) for part in command)
    print("+ " + printable, flush=True)
    try:
        result = subprocess.run(
            [str(part) for part in command],
            cwd=str(cwd) if cwd else None,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=timeout,
        )
    except (OSError, subprocess.TimeoutExpired) as error:
        raise CheckError("cannot run {}: {}".format(printable, error)) from error
    if result.returncode != 0:
        tail = "\n".join((result.stdout + result.stderr).splitlines()[-40:])
        raise CheckError("command failed (exit {}): {}\n{}".format(
            result.returncode, printable, tail))
    return result.stdout + result.stderr


def configure(source: Path, build: Path, cache: Sequence[str], generator: Optional[str]) -> None:
    command = ["cmake", "-S", str(source), "-B", str(build), "-DCMAKE_BUILD_TYPE=Release"]
    if generator:
        command += ["-G", generator]
    command += [str(item) for item in cache]
    run(command)


def check_app_variant_manifest(build: Path) -> None:
    path = build / "tessera-variant.json"
    if not path.is_file():
        raise CheckError("tessera_add_app() did not write {}".format(path))
    try:
        manifest = json.loads(path.read_text(encoding="utf-8"))
    except json.JSONDecodeError as error:
        raise CheckError("app variant manifest is not JSON: {}".format(error)) from error
    if manifest.get("schema") != "tessera.variant/1":
        raise CheckError("app variant manifest schema: {!r}".format(manifest.get("schema")))
    if manifest.get("hooks") != []:
        raise CheckError("the hook-free consume fixture listed hooks: {!r}".format(
            manifest.get("hooks")))
    print("app variant manifest: schema tessera.variant/1, hooks []", flush=True)


def run_consumer_tests(build: Path, jobs: int) -> None:
    """The consumer's own test binary, written with the in-tree runner (issue #839)."""
    run(["cmake", "--build", str(build), "--config", "Release", "--parallel", str(jobs),
         "--target", "consume_minimal_tests"])
    executable = next((path for path in build.rglob("consume_minimal_tests*")
                       if path.is_file() and path.suffix in ("", ".exe")), None)
    if executable is None:
        raise CheckError("minimal app test executable not found under {}".format(build))
    report = build / "consume-tests.junit.xml"
    run([str(executable), "--junit=" + str(report)], cwd=build)
    if not report.is_file() or 'tests="1" failures="0"' not in report.read_text(encoding="utf-8"):
        raise CheckError("the consumer test run did not report one passing case")


def build_and_run(build: Path, jobs: int) -> str:
    # Explicit target: in the FetchContent route the fixture project's ALL also contains every
    # tessera target added by the subproject; building only the app exercises its dependency graph.
    run(["cmake", "--build", str(build), "--config", "Release", "--parallel", str(jobs),
         "--target", "consume_minimal_app"])
    executable_name = "consume_minimal_app"
    candidates = [build / executable_name, build / "Release" / executable_name,
                  build / (executable_name + ".exe"),
                  build / "Release" / (executable_name + ".exe")]
    executable = next((path for path in candidates if path.is_file()), None)
    if executable is None:
        matches = [
            path for path in build.rglob(executable_name + "*")
            if path.is_file() and path.suffix in ("", ".exe")
        ]
        if not matches:
            raise CheckError("minimal app executable not found under {}".format(build))
        executable = matches[0]
    output = run([str(executable)], cwd=build)
    if "consume_minimal_app: ok" not in output:
        raise CheckError("minimal app did not print its ok line: {}".format(output.strip()))
    if sys.platform.startswith("linux") and shutil.which("ldd"):
        linked = run(["ldd", str(executable)])
        for unwanted in ("libstdc++", "libgcc_s"):
            if unwanted in linked:
                raise CheckError(
                    "consumer linked the dynamic C/C++ runtime ({}); ADR-012 requires static".format(
                        unwanted))
    print(output.strip(), flush=True)
    check_app_variant_manifest(build)
    run_consumer_tests(build, jobs)
    return output


def check_installed_prefix(prefix: Path) -> None:
    exe_suffix = ".exe" if sys.platform == "win32" else ""
    required = [
        "include/tessera/ui/scene/node.hpp",
        "include/tessera/app/window.hpp",
        "include/tessera/compiler/ir/module.hpp",
        "include/tessera/testing/test_case.hpp",
        "bin/tessera_codegen" + exe_suffix,
        "bin/tessera_identity" + exe_suffix,
        "lib/cmake/Tessera/TesseraConfig.cmake",
        "lib/cmake/Tessera/TesseraConfigVersion.cmake",
        "lib/cmake/Tessera/TesseraTargets.cmake",
        "lib/cmake/Tessera/TesseraDeps.cmake",
        "lib/cmake/Tessera/TesseraApp.cmake",
        "lib/cmake/Tessera/tessera_app_variant.cmake",
        "share/tessera/packages/tessera-ui/tessera-package.json",
        "share/tessera/packages/tessera-fonts/ibm-plex/fonts/IBMPlexSans-Regular.ttf",
        "share/tessera/licenses/LICENSE",
        "share/tessera/licenses/THIRD_PARTY_NOTICES.md",
        "share/tessera/licenses/THIRD_PARTY_LICENSES.txt",
        "share/tessera/licenses/sbom.spdx.json",
        "share/tessera/tessera-variant.json",
    ]
    missing = [relative for relative in required if not (prefix / relative).is_file()]
    if missing:
        raise CheckError("installed prefix is missing: {}".format(", ".join(missing)))
    print("installed layout: {} checked file(s) present".format(len(required)), flush=True)


def check_recipe_metadata(source: Path) -> None:
    manifest_path = source / "ports" / "tessera" / "vcpkg.json"
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if manifest.get("name") != "tessera" or manifest.get("license") != "MIT":
        raise CheckError("ports/tessera/vcpkg.json does not name tessera/MIT")
    portfile = (source / "ports" / "tessera" / "portfile.cmake").read_text(encoding="utf-8")
    for token in ("vcpkg_from_git", "vcpkg_cmake_configure", "TESSERA_PORT_SOURCE_DIR",
                  "tessera_codegen", "vcpkg_install_copyright"):
        if token not in portfile:
            raise CheckError("ports/tessera/portfile.cmake lacks {}".format(token))
    for recipe in (source / "conanfile.py",
                   source / "tests" / "consume" / "minimal" / "conanfile.py"):
        ast.parse(recipe.read_text(encoding="utf-8"), filename=str(recipe))
    conan = (source / "conanfile.py").read_text(encoding="utf-8")
    for token in ("CMakeToolchain", "TESSERA_INSTALL", "tessera_codegen", "cmake_find_mode"):
        if token not in conan:
            raise CheckError("conanfile.py lacks {}".format(token))
    print("recipe metadata: vcpkg manifest/portfile and Conan recipes parse", flush=True)


def assert_subproject_defaults(build: Path) -> None:
    cache = (build / "CMakeCache.txt").read_text(encoding="utf-8", errors="replace")
    expected = {
        "TESSERA_BUILD_TESTS": "OFF",
        "TESSERA_BUILD_POC": "OFF",
        "TESSERA_BUILD_TOOLS": "OFF",
        "TESSERA_BUILD_GALLERY": "OFF",
        "TESSERA_INSTALL": "OFF",
    }
    for key, value in expected.items():
        line = "{}:BOOL={}".format(key, value)
        if line not in cache:
            raise CheckError("FetchContent (subproject) cache did not default {}={}".format(
                key, value))
    print("FetchContent defaults: tests/POC/tools/gallery/install OFF", flush=True)


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--source", default=str(REPO_ROOT), help="Tessera checkout to consume")
    parser.add_argument("--work-root", default=str(REPO_ROOT / "build" / "consume-check"),
                        help="scratch directory for the package build, prefix and consumer builds")
    parser.add_argument("--jobs", type=int, default=4, help="parallel build jobs")
    parser.add_argument("--generator", default=None,
                        help="CMake generator (default: Ninja when on PATH, else CMake's default)")
    parser.add_argument("--keep", action="store_true", help="keep the scratch directory on success")
    args = parser.parse_args(argv)

    source = Path(args.source).resolve()
    work = Path(args.work_root).resolve()
    fixture = source / "tests" / "consume" / "minimal"
    if not (source / "CMakeLists.txt").is_file() or not (fixture / "CMakeLists.txt").is_file():
        print("error: --source is not a Tessera checkout: {}".format(source), file=sys.stderr)
        return 2
    generator = args.generator
    if generator is None and shutil.which("ninja"):
        generator = "Ninja"
    try:
        check_recipe_metadata(source)
        if work.exists():
            shutil.rmtree(work)
        work.mkdir(parents=True, exist_ok=True)
        prefix = work / "prefix"
        package_build = work / "package-build"
        configure(
            source,
            package_build,
            [
                "-DTESSERA_BUILD_TESTS=OFF",
                "-DTESSERA_BUILD_POC=OFF",
                "-DTESSERA_BUILD_TOOLS=OFF",
                "-DTESSERA_BUILD_GALLERY=OFF",
                "-DTESSERA_BUILD_VULKAN=OFF",
                "-DTESSERA_ENABLE_THORVG=OFF",
                "-DTESSERA_ENABLE_VIEWER3D=OFF",
                "-DTESSERA_APPFW_SQLITE=OFF",
                "-DTESSERA_STATIC_RUNTIME=ON",
                "-DTESSERA_INSTALL=ON",
                "-DBUILD_SHARED_LIBS=OFF",
                "-DTESSERA_USE_COMPILER_CACHE=ON",
            ],
            generator,
        )
        run(["cmake", "--build", str(package_build), "--config", "Release",
             "--target", "tessera_sdk_package", "--parallel", str(args.jobs)])
        run(["cmake", "--install", str(package_build), "--prefix", str(prefix),
             "--config", "Release"])
        check_installed_prefix(prefix)

        installed_build = work / "consume-installed"
        configure(
            fixture,
            installed_build,
            ["-DCMAKE_PREFIX_PATH=" + str(prefix), "-DTESSERA_USE_COMPILER_CACHE=ON"],
            generator,
        )
        build_and_run(installed_build, args.jobs)

        fetch_build = work / "consume-fetchcontent"
        configure(
            fixture,
            fetch_build,
            [
                "-DTESSERA_USE_FETCHCONTENT=ON",
                "-DTESSERA_SOURCE_DIR=" + str(source),
                "-DTESSERA_BUILD_VULKAN=OFF",
                "-DTESSERA_ENABLE_THORVG=OFF",
                "-DTESSERA_ENABLE_VIEWER3D=OFF",
                "-DTESSERA_USE_COMPILER_CACHE=ON",
            ],
            generator,
        )
        assert_subproject_defaults(fetch_build)
        build_and_run(fetch_build, args.jobs)
        print("consume check: installed package and FetchContent both passed", flush=True)
    except CheckError as error:
        print("error: {}".format(error), file=sys.stderr)
        return 1
    if not args.keep:
        shutil.rmtree(work, ignore_errors=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())

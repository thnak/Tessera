#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""CI proof of the package-manager consumption routes (issue #1846): vcpkg overlay and Conan.

Builds the minimal external app (`tests/consume/minimal`) through the vcpkg overlay port or the
Conan recipe, using the real tools from PATH (or VCPKG_ROOT). `scripts/check_consume.py` covers the
installed-package and FetchContent routes without either tool.

Usage:
  python -B scripts/ci/consume_alternatives.py vcpkg --source DIR --work DIR [--jobs N]
  python -B scripts/ci/consume_alternatives.py conan --source DIR --work DIR [--jobs N]

Exit codes: 0 pass, 1 build/consumer failure, 2 setup/tool missing.
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path
from typing import List, Optional, Sequence


def run(command: Sequence[str], cwd: Optional[Path] = None,
        env: Optional[dict] = None, allow_fail: bool = False) -> subprocess.CompletedProcess:
    printable = " ".join(str(part) for part in command)
    print("+ " + printable, flush=True)
    try:
        result = subprocess.run([str(part) for part in command],
                                cwd=str(cwd) if cwd else None, env=env,
                                capture_output=True, text=True, encoding="utf-8",
                                errors="replace")
    except OSError as error:
        if allow_fail:
            return subprocess.CompletedProcess(command, 1, "", str(error))
        print("error: cannot run {}: {}".format(printable, error), file=sys.stderr)
        raise SystemExit(2)
    if result.returncode != 0 and not allow_fail:
        # The two streams interleave badly in a concatenation: a build tool prints its progress on
        # stdout and the compiler's error on stderr, so a plain tail of stdout+stderr keeps the
        # progress and drops the error. Tail each stream separately, and also surface every
        # diagnostic line from the whole output: with a parallel build the failing job's message
        # can sit far above the tail while unrelated jobs finish after it.
        out_lines = (result.stdout or "").splitlines()
        err_lines = (result.stderr or "").splitlines()
        pattern = re.compile(
            r"error:|error\s+[A-Z]+\d+|fatal error|undefined reference|No rule to make|"
            r"Error [0-9]+|Killed|FAILED|CMake Error", re.IGNORECASE)
        diagnostics = [line for line in out_lines + err_lines if pattern.search(line)]
        print("error: command failed (exit {}): {}\n--- diagnostics ({} line(s)) ---\n{}\n"
              "--- stdout (tail) ---\n{}\n--- stderr (tail) ---\n{}".format(
                  result.returncode, printable, len(diagnostics),
                  "\n".join(diagnostics[-40:]), "\n".join(out_lines[-40:]),
                  "\n".join(err_lines[-40:])), file=sys.stderr)
        raise SystemExit(1)
    return result


def find_executable(name: str, extra: Sequence[Path] = ()) -> Optional[str]:
    found = shutil.which(name)
    if found:
        return found
    for directory in extra:
        for suffix in ("", ".exe"):
            candidate = directory / (name + suffix)
            if candidate.is_file():
                return str(candidate)
    return None


def fixture_exe(build: Path) -> Path:
    matches = [
        path for path in build.rglob("consume_minimal_app*")
        if path.is_file() and path.suffix in ("", ".exe")
        and path.name.startswith("consume_minimal_app")
    ]
    if not matches:
        print("error: consume_minimal_app not found under {}".format(build), file=sys.stderr)
        raise SystemExit(1)
    return matches[0]


def run_app(executable: Path) -> None:
    result = run([str(executable)], cwd=executable.parent)
    if "consume_minimal_app: ok" not in result.stdout:
        print("error: minimal app did not print its ok line: {}".format(result.stdout.strip()),
              file=sys.stderr)
        raise SystemExit(1)
    if sys.platform.startswith("linux") and shutil.which("ldd"):
        linked = run(["ldd", str(executable)]).stdout
        for unwanted in ("libstdc++", "libgcc_s"):
            if unwanted in linked:
                print("error: consumer linked the dynamic C/C++ runtime ({})".format(unwanted),
                      file=sys.stderr)
                raise SystemExit(1)
    print(result.stdout.strip(), flush=True)


def consume_vcpkg(source: Path, work: Path, jobs: int) -> int:
    root_value = os.environ.get("VCPKG_ROOT")
    root = Path(root_value) if root_value else None
    vcpkg = find_executable("vcpkg", [root] if root else [])
    if not vcpkg:
        print("error: vcpkg not found (set VCPKG_ROOT or put vcpkg on PATH)", file=sys.stderr)
        return 2
    root = Path(vcpkg).resolve().parent
    triplet = "x64-windows-static" if sys.platform == "win32" else "x64-linux"
    fixture = source / "tests" / "consume" / "minimal"
    installed = work / "vcpkg-installed"
    build = work / "consume-vcpkg"
    env = os.environ.copy()
    env["TESSERA_PORT_SOURCE_DIR"] = str(source)
    # vcpkg gives a port a cleaned environment on Windows; without this the variable is dropped
    # and the port silently builds its pinned commit instead of this checkout.
    env["VCPKG_KEEP_ENV_VARS"] = ";".join(
        filter(None, [env.get("VCPKG_KEEP_ENV_VARS"), "TESSERA_PORT_SOURCE_DIR"]))
    env["VCPKG_ROOT"] = str(root)
    run([vcpkg, "install", "tessera",
         "--overlay-ports=" + str(source / "ports"),
         "--x-install-root=" + str(installed),
         "--triplet=" + triplet,
         # The source directory is not part of the ABI hash: a cached package could be stale.
         "--binarysource=clear"], cwd=work, env=env)
    toolchain = root / "scripts" / "buildsystems" / "vcpkg.cmake"
    run(["cmake", "-S", str(fixture), "-B", str(build), "-G", "Ninja",
         "-DCMAKE_BUILD_TYPE=Release",
         "-DCMAKE_TOOLCHAIN_FILE=" + str(toolchain),
         "-DVCPKG_INSTALLED_DIR=" + str(installed),
         "-DVCPKG_TARGET_TRIPLET=" + triplet,
         "-DVCPKG_MANIFEST_MODE=OFF"], env=env)
    run(["cmake", "--build", str(build), "--parallel", str(jobs)], env=env)
    run_app(fixture_exe(build))
    print("vcpkg overlay port: minimal app built and ran", flush=True)
    return 0


def consume_conan(source: Path, work: Path, jobs: int) -> int:
    conan = find_executable("conan")
    if not conan:
        print("error: conan not found on PATH (pip install conan==2.35.0)", file=sys.stderr)
        return 2
    fixture = source / "tests" / "consume" / "minimal"
    consumer = work / "conan-consumer"
    run([conan, "profile", "detect", "--force"], allow_fail=True)
    run([conan, "create", str(source), "--build=missing",
         "-o", "tessera/*:shared=False", "-s", "build_type=Release"])
    run([conan, "install", str(fixture), "--build=missing",
         "-s", "build_type=Release", "-of", str(consumer)])
    run([conan, "build", str(fixture), "-s", "build_type=Release", "-of", str(consumer)])
    run_app(fixture_exe(consumer))
    print("Conan recipe: minimal app built and ran", flush=True)
    return 0


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("tool", choices=("vcpkg", "conan"))
    parser.add_argument("--source", required=True, help="Tessera checkout")
    parser.add_argument("--work", required=True, help="scratch directory")
    parser.add_argument("--jobs", type=int, default=4)
    args = parser.parse_args(argv)
    source = Path(args.source).resolve()
    work = Path(args.work).resolve()
    if not (source / "ports" / "tessera" / "portfile.cmake").is_file():
        print("error: --source is not a Tessera checkout: {}".format(source), file=sys.stderr)
        return 2
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True, exist_ok=True)
    if args.tool == "vcpkg":
        return consume_vcpkg(source, work, args.jobs)
    return consume_conan(source, work, args.jobs)


if __name__ == "__main__":
    sys.exit(main())

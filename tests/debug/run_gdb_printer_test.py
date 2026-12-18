#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Run the gdb pretty-printer batch test (issue #1843).

Loads `tessera-gdb.py`, stops the `tessera_debug_probe` fixture inside `tessera_debug_stop()` while
every summarizable runtime value is alive, and asserts the printed summaries. Deterministic, no
network, uses only the local probe binary and whatever gdb the caller names.

Exit codes: 0 pass, 1 assertion/process failure, 77 gdb absent (CTest SKIP_RETURN_CODE), 2 usage.
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

NAMES = [
    "root",
    "observable",
    "length",
    "color",
    "text",
    "view",
    "numbers",
    "map",
    "small",
    "handle",
    "timer",
    "window",
    "query",
    "service",
    "item",
    "draw",
    "binding",
]

# One required substring per printed value. The strings match the scripts' documented output;
# a formatting change updates both scripts and this table together.
EXPECTED = {
    "root": ["Node{", "id=42", "kind=View", "children=1", "box=(10, 20, 100, 50)",
             "dirty=Style|Layout|Paint|Render|Children", "element_id=#"],
    "observable": ["Observable{value=7, version=0, observers=0, dirty=false}"],
    "length": ["ComputedValue{Width: 12.5px}"],
    "color": ["ColorRgba{rgba(255, 128, 64, 255) #ff8040ff}"],
    "text": ['"hello tessera"'],
    "view": ['"view"'],
    "numbers": ["vector(3)[1, 2, 3]"],
    "map": ['StringMap{"alpha": 1, "beta": 2}'],
    "small": ['InlineList(3)["one", "two", "three"]'],
    "handle": ["Handle{index=5, generation=2}"],
    "timer": ["TimerId{slot=3, generation=7}"],
    "window": ["WindowId{value=5}"],
    "query": ["QueryId{value=9}"],
    "service": ["ServiceId{value=11}"],
    "item": ["VirtualItemId{value=13}"],
    "draw": ['ImageDraw{asset="logo.png", rect=(1, 2, 3, 4), raster=16x8, fit=Cover}'],
    "binding": ["RemoteImageBinding{leases=0, detached=false, ambient=true}"],
}


def quote_gdb_path(path: Path) -> str:
    # gdb's `source` statement does not strip double quotes; backslash-escape spaces instead.
    return str(path).replace(" ", "\\ ")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--gdb", default="")
    parser.add_argument("--printer", required=True)
    parser.add_argument("--probe", required=True)
    parser.add_argument("--work", required=True)
    parser.add_argument("--cwd", default="")
    args = parser.parse_args()

    gdb = args.gdb or shutil.which("gdb") or ""
    if not gdb or not shutil.which(gdb):
        print("gdb_printer: skipped (gdb not installed)")
        return 77

    printer = Path(args.printer).resolve()
    probe = Path(args.probe).resolve()
    work = Path(args.work).resolve()
    work.mkdir(parents=True, exist_ok=True)
    script = work / "gdb_probe.gdb"
    names = ", ".join('"%s"' % name for name in NAMES)
    script.write_text(
        "set pagination off\n"
        "set confirm off\n"
        "source %s\n"
        "break tessera_debug_stop\n"
        "run\n"
        "up\n"
        "python\n"
        "import gdb\n"
        "for name in [%s]:\n"
        "    try:\n"
        '        out = gdb.execute("print " + name, to_string=True).strip().replace("\\n", " ")\n'
        '        print("TESSERA_PRINT %%s=%%s" %% (name, out))\n'
        "    except Exception as error:\n"
        '        print("TESSERA_PRINT %%s=<error %%r>" %% (name, error))\n'
        "end\n"
        "quit\n" % (quote_gdb_path(printer), names),
        encoding="utf-8",
    )

    try:
        completed = subprocess.run([gdb, "-q", "-batch", "-nx", "-x", str(script),
                                    str(probe)],
                                   capture_output=True, text=True, encoding="utf-8",
                                   errors="replace", timeout=120,
                                   cwd=args.cwd or None,
                                   env={**os.environ, "DEBUGINFOD_URLS": ""})
    except (OSError, subprocess.TimeoutExpired) as error:
        print("FAIL: gdb did not run: %s" % error)
        return 1

    output = (completed.stdout or "") + "\n" + (completed.stderr or "")
    printed = {}
    for line in output.splitlines():
        marker = "TESSERA_PRINT "
        if marker in line:
            rest = line.split(marker, 1)[1]
            if "=" in rest:
                name, text = rest.split("=", 1)
                printed[name.strip()] = text.strip()

    failures = []
    if completed.returncode != 0:
        failures.append("gdb exited %d" % completed.returncode)
    for name in NAMES:
        if name not in printed:
            failures.append("%s: not printed" % name)
            continue
        for needle in EXPECTED[name]:
            if needle not in printed[name]:
                failures.append("%s: missing %r in %s" % (name, needle, printed[name]))
    if failures:
        for failure in failures:
            print("FAIL: " + failure)
        print("--- gdb output ---")
        print(output)
        return 1
    print("gdb_printer: ok (%d values)" % len(NAMES))
    return 0


if __name__ == "__main__":
    sys.exit(main())

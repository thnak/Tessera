# guibench

The Tessera implementation of the **app** scenario of [gui-bench](https://github.com/zortax/gui-bench): a
1280x800 analytics dashboard (sidebar, top bar, four metric cards, a revenue chart, a filter card and an
orders table of `--rows` real, non-virtualized rows), so Tessera can later be benchmarked against the Rust
GUI frameworks of that suite. Built like [samples/notes](../notes/README.md): TSX screens, `tessera_codegen`,
and a C++ service that owns the data.

Phase 1 is the Overview page with every interaction of the reference (nav click and hover, row hover,
chart segments, compare, status filters, search, AMOUNT sort, the live switch with its 100 ms timer and
the spinner, the export menu). The Messages feed and the empty page are in too. What was built by hand
because Tessera has no such feature is listed in [IDIOMS.md](IDIOMS.md).

## Layout

```text
guibench/
|-- tessera.json         project configuration
|-- CMakeLists.txt       builds the app against a Tessera checkout (route B)
|-- ui/                  App.tsx and one component per repeated item, app.css, services.json, types.tsx
`-- src/                main.cpp (window, --capture), model.* (the spec's data functions, pure C++),
                         dashboard_service.* (the state), App/NavRow/... developer classes
```

## Build and run

Windows (MSVC, Vulkan SDK with `VULKAN_SDK` set), from `samples/guibench`. The framework is built as part
of this project (`-DTESSERA_SOURCE_DIR`), so the first build takes a while.

```powershell
cmake --preset vs2026 -DTESSERA_SOURCE_DIR=<path to the Tessera checkout>
cmake --build --preset vs2026-release --target guibench
# run from the project root: the library sheets, the theme and the fonts load from here
.\build\vs2026\Release\guibench.exe                   # the window, 30 orders
.\build\vs2026\Release\guibench.exe --rows 1000       # a bigger table
.\build\vs2026\Release\guibench.exe --frames 300      # stop after 300 frames
.\build\vs2026\Release\guibench.exe --capture out.png # one windowless frame
```

Linux: `cmake --preset release -DTESSERA_SOURCE_DIR=...` and `./build/release/guibench`; `--capture` runs
headless on Mesa lavapipe.

The framework's own Linux build also builds this target (top-level `CMakeLists.txt`) and runs
`ctest -R guibench_bench_smoke` (one iteration of every probe), so an API change that breaks the
benchmark fails CI.

`--bench N [--bench-only NAME]` (window mode; the orders and messages lists are not windowed, as the spec asks, see [IDIOMS.md](IDIOMS.md)) applies N input-equivalent calls per scenario (menu, compare, struct3,
filter, sort, search, segment, page-messages, live-tick, hover, scroll, idle) and prints the median wall time
and UI-thread CPU time until the first presented frame; `--bench-only` runs one scenario for a profiler. On a many-core Linux box run it through
[`bench-isolated.sh`](bench-isolated.sh): the UI-thread CPU time is 2 to 3 times lower, and no longer
bimodal, when the process is pinned to one core.

To run it in the gui-bench suite (the runner, fakeland and the adapter) see [gui-bench/README.md](gui-bench/README.md).

Variants (#1298 slice 0): `-DGUIBENCH_VARIANT=flat` builds the row components with the wrappers of the three fusible patterns removed by hand (the upper bound of node fusion); `nested` (the default) is the app as authored. The variant is staged into `ui/variant/` at configure time, so one source tree holds one. [`flat-compare.sh`](flat-compare.sh) checks the two render pixel-identical; numbers are in [perf-fusion-slice0.md](../../docs/design/perf-fusion-slice0.md).

Flags: `--rows N` (orders and messages, default 30), `--frames N`, `--live` (start with the live switch on),
`--capture FILE` with the state flags `--nav I --segment I --compare --uncheck K --search TEXT --sort
--live-ticks N --menu`, and `--width/--height/--font`.

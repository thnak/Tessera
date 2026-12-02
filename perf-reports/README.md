# perf-reports

Repeatable CPU perf reports, kept across optimization rounds so rounds can be compared. Raw
`perf.data` never goes into the repository; only the extracted tables do.

## Layout

```text
perf-reports/guibench/<yyyymmdd>-<shortsha>-<label>/
|-- meta.json        commit, dirty flag, compiler, flags, CPU, kernel, perf version, rows, runs, event groups
|-- counters.json    per scenario: per event median/min/max/n (UI thread), derived ratios, worker-thread
|                    cycles and instructions, the bench's wall and UI-thread CPU ms
|-- top_self_<scenario>.tsv            top 50 symbols by self cycles (percent of UI-thread samples)
|-- top_children_<scenario>.tsv        top 50 by inclusive cycles (percent, self percent, symbol)
|-- top_cachemiss_self_<scenario>.tsv  top 50 by self cache-misses
|-- layout.txt       sizeof / alignof / cache lines / field offsets of the per-node objects
`-- summary.md       the counter table and the top 5 self symbols per scenario
```

`<label>` says what the build is (`base`, `round1`). A report whose tree was not committed is marked
`dirty` in `meta.json`.

## Scenarios

The probes are `guibench --bench N --bench-only NAME` (`samples/guibench/src/bench.cpp`): menu, compare,
filter, sort, search, page-messages and hover (hover is an idle frame in this harness: a synthetic pointer
move does not turn `:hover` on). Each applies one input-equivalent call, runs to the first presented
frame, and settles. The bench prints `bench-begin` after its warm-up iteration and `bench-end` after the
last, and the collector attaches perf between the two, so only the timed iterations are counted. The
iteration count is calibrated per scenario so a run lasts about `--target-seconds` (default 4); counters
are also stored per iteration, which is what `compare` uses, so reports with different counts compare.

## Counters

`perf stat -p PID --per-thread` on the running guibench, one group of at most four hardware events per
run so nothing is multiplexed, several runs per group (default 5):

| group | events |
|---|---|
| 1 | cycles, instructions, branches, branch-misses |
| 2 | L1-dcache-loads, L1-dcache-load-misses, LLC-loads, LLC-load-misses |
| 3 | dTLB-load-misses, cache-references, cache-misses, page-faults, task-clock |

The counts are the UI thread's (tid equal to pid). The software rasterizer's worker threads of a GPU-less
host are summed apart under `workers`. Derived values are ratios of the per-event medians: IPC, branch,
L1d, LLC and cache miss percentages, and misses per thousand instructions (MPKI).

## Commands

```bash
# on a Linux host with perf and Xvfb (perf_event_paranoid <= 1), from the repo root
python3 scripts/perf_report.py collect --guibench build/guibench --cwd samples/guibench \
    --build-dir build --commit "$(git rev-parse HEAD)" --label round1 \
    --layout-dump build/tessera/tools/perf/tessera_layout_dump --rows 3000 --runs 5 --target-seconds 4

# anywhere
python3 scripts/perf_report.py compare perf-reports/guibench/<A> perf-reports/guibench/<B>
```

`compare` prints per scenario the wall and UI-thread time, cycles, instructions, IPC, miss rates and MPKI
with deltas, and the symbols whose cost moved most. Shares are of each run's own samples, so the compare
also scales them by the run's median cycles (estimated Mcycles) to make a symbol's cost comparable when
the total changes.

Build the profiled binary like this (GCC 15 ICEs in var-tracking at `-g`, hence the last flag):

```bash
cmake -S samples/guibench -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_CXX_FLAGS="-fno-omit-frame-pointer -fno-var-tracking" -DTESSERA_SOURCE_DIR=<checkout>
ninja -C build guibench tessera_layout_dump
```

Findings from the first two reports: [layout-findings.md](layout-findings.md). Each report also carries
the MSVC dumps (`layout_msvc.txt`, Release; `layout_msvc_debug.txt`), made with
`cl /std:c++latest /O2 /I include /I src/ui/layout /I third_party/yoga tools/perf/layout_dump.cpp`
(no link libraries: the tool only measures).

## Layout dump

`tessera_layout_dump` (`tools/perf/layout_dump.cpp`) prints the memory layout of the objects the whole-tree
passes touch. `OVER-64` marks an object larger than a cache line; `STRADDLES` marks a field that crosses a
line when the object starts on one (the allocator gives 16 B alignment, so a real object often does not).
It reads private members on purpose (`#define private public`); nothing links it into a product.

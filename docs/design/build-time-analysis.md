# Build-time analysis

Status: measurement note. Phase A (include graph, no build) is done; Phase B (time-trace, PCH trial,
third-party flags) is **pending** because the Linux build box was saturated when this was written
(1-minute load 35-40 on 28 cores, two other agents building; the rule was to build only below 12).
Nothing in the product build (flags, headers, CMake) changes in this note's PR: changes follow once the
owner picks from the ranked list below.

## Why

A guibench build of 1496 steps on the Linux box measured compile CPU **3506 s** against link **108 s**.
So compile time is the cost, link is about 3%. Known from that build:

| Fact | Value |
|---|---|
| Largest single TU (translation unit) | `harfbuzz.cc` (third-party single TU), 110 s |
| Slowest project TUs | 15-20 s each: `src/compiler/lowering/src/{module,binding,hook,node}_lowering.cpp`, `src/compiler/codegen/src/{emit_base,emit_window,emit_forms,emit_composition,emit_dynamic_header,emit_behaviors}.cpp`, `tools/codegen/{regenerate,add_on_resources}.cpp` |
| Files including `<iostream>` | about 1088 (this report counts 1110 on current main) |
| PCH (precompiled header), unity build, fast linker | none configured |
| ccache hit rate (local) | 63%; ccache or sccache is already wired by [`cmake/CompilerCache.cmake`](../../cmake/CompilerCache.cmake) |

The 12 slow TUs plus harfbuzz sum to roughly 310 s, under 9% of compile CPU. The other 91% is the
long tail of about 3000 ordinary TUs, which is where a broad change (PCH, fewer includes) pays.

## Tools added

- [`scripts/include_fanin.py`](../../scripts/include_fanin.py): stdlib-only, deterministic include-graph report
  (fan-in, size-weighted fan-in, std header counts, heavy std headers inside headers, parse volume per TU).
  Tests: [`scripts/tests/test_include_fanin.py`](../../scripts/tests/test_include_fanin.py). Run
  `python scripts/include_fanin.py --json out.json > report.md`.
- [`scripts/trace_summary.py`](../../scripts/trace_summary.py): summarises clang `-ftime-trace` JSON (frontend vs
  backend, headers by self parse time, instantiations by self time, std::format / stream / map /
  function families, slowest optimised functions) without ClangBuildAnalyzer. Tests:
  [`scripts/tests/test_trace_summary.py`](../../scripts/tests/test_trace_summary.py).

### What the fan-in report misses

It counts every `#include` whatever its `#if` (other platforms and disabled backends are over-counted),
ignores macro includes, does not parse per-target CMake include directories (it uses `include/`, every
`<dir>/include`, `src/`, the root, and an unambiguous path-suffix match), cannot see generated headers
(196 of 30999 edges, 0.6%, are unresolved, mostly generated `*.g.hpp` and sample headers), skips
`third_party/`, and assumes include guards. Read it as an upper bound on parse volume and as an exact
statement of "who includes whom", not as a time measurement. Fan-in times header size is a proxy for parse
cost; the time-trace step below is the real measurement.

## Phase A results (main at 5e99bc3d)

2993 TUs (tests 1507, src 1326, tools 160), 1694 headers, 30999 include edges. Mean **4566** project
header lines reachable per TU, median 2049: a long tail of fat TUs (the heaviest, `src/app/window_*.cpp`
and `tools/codegen/*canvas*.cpp`, reach 28k-33k lines through about 300 headers).

### Top headers by fan-in (rebuilt when touched)

Fan-in is the number of TUs that transitively include the header, so it is also the number of TUs a
change to it rebuilds. Ten headers are included by more than 25% of all TUs.

| Header | Fan-in | % of TUs | Lines |
|---|---|---|---|
| `include/tessera/detail/cache_line.hpp` | 1307 | 43.7 | 94 |
| `include/tessera/rendering/rhi/types.hpp` | 1251 | 41.8 | 474 |
| `include/tessera/ui/style/symbol.hpp` | 1005 | 33.6 | 68 |
| `include/tessera/ui/style/parser.hpp` | 821 | 27.4 | 53 |
| `include/tessera/ui/style/property_id.hpp` | 804 | 26.9 | 80 |
| `include/tessera/ui/style/selector.hpp` | 788 | 26.3 | 127 |
| `include/tessera/ui/style/style_environment.hpp` | 779 | 26.0 | 92 |
| `include/tessera/ui/style/cascade.hpp` | 776 | 25.9 | 451 |
| `include/tessera/ui/style/style_defaults.hpp` | 776 | 25.9 | 96 |
| `include/tessera/ui/style/style_value.hpp` | 776 | 25.9 | 57 |
| `include/tessera/hal/geometry.hpp` | 765 | 25.6 | 30 |
| `include/tessera/ui/scene/node_types.hpp` | 756 | 25.3 | 76 |

The full top 40, the size-weighted top 40 and the per-TU volume list come from the script. The
size-weighted leaders are `rhi/types.hpp` (about 590k line-includes), `style/cascade.hpp`,
`rhi/device.hpp`, `scene/paint_data.hpp`, `scene/node.hpp`, `paint/paint_sink.hpp`,
`paint/paint_cache.hpp` and `hal/window.hpp`.

How they get everywhere (direct header includers, from the same graph):

- `cache_line.hpp` is reached through only 9 headers, among them `scene/node.hpp`, `ui/input.hpp`,
  `style/parser.hpp` and `gpu/vertex2d.hpp`; it is tiny, so its cost is the include edge it rides, not its
  own parse.
- `rhi/types.hpp` has 95 header includers, including `rhi/device.hpp`, the whole `gpu/` family and
  `app/window.hpp`. Anything that only needs a handle or enum name pays for 474 lines and `<cmath>`.
- `style/cascade.hpp` (451 lines) has 40 header includers (layout engine, paint caches, animation,
  accessibility tree, dormancy). Most of them need a computed-style type name, not the cascade.
- `style/symbol.hpp` rides in through `scene/node_identity.hpp`, so every file that touches a scene node
  gets the selector-engine front.

### Standard library (transitive TU counts, of 2993)

| Header | TUs | Direct includers |
|---|---|---|
| `<cstdint>` | 2837 | 740 |
| `<string_view>` | 2762 | 958 |
| `<cstddef>` | 2721 | 582 |
| `<vector>` | 2672 | 995 |
| `<string>` | 2653 | 1462 |
| `<optional>` | 2337 | 261 |
| `<memory>` | 2234 | 479 |
| `<span>` | 2197 | 132 |
| `<utility>` | 1984 | 908 |
| `<algorithm>` | 1764 | 888 |
| `<expected>` | 1666 | 52 |
| `<array>` | 1657 | 348 |
| `<cmath>` | 1530 | 637 |
| `<iostream>` | 1360 | 1059 |
| `<map>` | 1349 | 139 |
| `<unordered_map>` | 1273 | 24 |
| `<mutex>` | 1181 | 18 |
| `<functional>` | 1083 | 26 |

The set `<string> <vector> <cstdint> <string_view> <utility> <algorithm> <memory> <optional> <array>
<span> <expected>` is reached by 56% to 95% of TUs, so it is the right PCH candidate. `<iostream>` is
reachable from 1360 TUs and 1199 files include it directly, 1084 of them in `tests/` (each test has its own `check` helper
that prints with `std::cerr`); only 15 files use `include/tessera/testing/expect.hpp`, so that header is not the lever.
Measured with gcc 15 (`-std=c++23 -O0`, 10 runs, loaded box): a TU with `<string>` and `<vector>` costs 0.38 s CPU,
adding `<iostream>` makes it 1.05 s, so `<iostream>` is about 0.68 s per TU.

Heavy standard headers inside project **headers** (not .cpp), each one taxes every includer:

| Header | Project headers that include it |
|---|---|
| `<functional>` | 105 (`app/window.hpp`, most of `appfw/`, ...) |
| `<iostream>` | 51 in headers (test support); 1084 test `.cpp` include it directly |
| `<map>` | 42 (`style/cascade.hpp`, paint caches, `appfw/`) |
| `<unordered_map>` | 38 (`ui/frame_pipeline.hpp`, caches, `damage_pass.hpp`) |
| `<filesystem>` | 12, mostly `tools/codegen` and test support |
| `<chrono>` | 11 |
| `<sstream>` | 3 (`testing/expect.hpp`, two test util headers) |
| `<regex>`, `<format>` | 0 |

### The slow TUs are not header-bound

Header volume reachable from the 12 slow TUs (project lines and std headers):

| TU | Own lines | Project headers | Project lines reachable |
|---|---|---|---|
| `lowering/src/module_lowering.cpp` | 564 | 53 | 4148 |
| `lowering/src/binding_lowering.cpp` | 416 | 43 | 3310 |
| `lowering/src/hook_lowering.cpp` | 409 | 42 | 3265 |
| `lowering/src/node_lowering.cpp` | 418 | 47 | 3915 |
| `codegen/src/emit_base.cpp` | 489 | 20 | 2541 |
| `codegen/src/emit_window.cpp` | 477 | 14 | 2056 |
| `codegen/src/emit_forms.cpp` | 475 | 15 | 1878 |
| `codegen/src/emit_composition.cpp` | 471 | 24 | 2921 |
| `codegen/src/emit_dynamic_header.cpp` | 415 | 24 | 2980 |
| `codegen/src/emit_behaviors.cpp` | 477 | 24 | 2805 |
| `tools/codegen/regenerate.cpp` | 562 | 80 | 5641 |
| `tools/codegen/add_on_resources.cpp` | 307 | 54 | 4285 |

All twelve sit at or around the median reachable volume (2049 lines) or modestly above it; they are 400
to 560 lines each and cost 15 to 20 s, an order of magnitude over a typical TU. So **header parsing is not
what makes them slow**; the body is (heavy inline template use, large string building or
`std::format`/stream chains, big functions in the optimiser). A PCH will not move them; trimming their
own code or splitting them might. Phase B1 settles which.

## Phase B protocol (pending)

Run only when `uptime` shows a 1-minute load under 12, re-checked before each step, with
`nice -n 19 taskset -c 20-27`, at most `-j4`, in a new directory (`~/w-bt`). Measure CPU seconds
(`/usr/bin/time -v` user+sys, or `perf stat` task-clock), never wall time.

1. **B1, time trace.** `cmake --preset ci -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -B ~/w-bt/build` (configure
   only), take the compile command of each of the 12 TUs from `compile_commands.json`, add
   `-ftime-trace -ftime-trace-granularity=500`, run once each, then
   `python scripts/trace_summary.py <trace.json files> --top 15`.
2. **B2, PCH trial.** Throwaway CMake edit (not committed): `target_precompile_headers(tessera_lowering_core
   PRIVATE <string> <vector> <cstdint> <string_view> <utility> <algorithm> <memory> <optional> <array>
   <span> <expected>)` and the same for `tessera_codegen`, `CCACHE_SLOPPINESS=pch_defines,time_macros`.
   Build both targets cold with and without, 3 runs each, report CPU seconds and spread; then a second
   run for the ccache effect.
3. **B3, third-party flags.** Compile `harfbuzz.cc` with the current flags, `-O1` and `-O2`, 3 runs each
   (CPU seconds), and check the output size and the text goldens. It is vendored via FetchContent in
   [`third_party/CMakeLists.txt`](../../third_party/CMakeLists.txt); only the flags it is built with would change,
   never its sources.

### Results

Not measured yet. Fill this table when the box is free and update the ranking.

| Measurement | Result |
|---|---|
| B1 frontend vs backend, per slow TU | pending |
| B1 top headers / instantiations | pending |
| B2 cold CPU seconds, tessera_lowering_core and tessera_codegen, with and without PCH (3 runs each) | pending |
| B2 second-run ccache effect (pch_defines,time_macros) | pending |
| B3 harfbuzz.cc CPU seconds at current flags, -O1, -O2 | pending |

## Ranked recommendation

Savings are **expectations to be confirmed by Phase B**, not measurements. Percentages are of 3506 s
compile CPU.

| # | Change | Expected saving | Risk |
|---|---|---|---|
| 1 | Shared PCH of the common std set (target_precompile_headers on the big libraries, reuse across targets with `REUSE_FROM`) | The std set is reachable from 56-95% of TUs; if parsing it costs 0.2-0.3 s per TU, that is up to 10-20% of compile CPU. Measured in B2 | Low: no source change; MSVC and clang-cl need the same list; ccache needs `pch_defines,time_macros` sloppiness; flags must match across reusing targets |
| 2 | Stop including heavy std headers from headers: `<functional>` (105 headers), `<map>` (42), `<unordered_map>` (38), `<iostream>` (51, mainly test support) | `<iostream>` costs about 0.68 s CPU per TU and 1084 test files include it directly (about 735 s of CPU); the fix is a light test output header (tracked in the test-err-stream work) or a PCH of the test targets, not `testing/expect.hpp` (15 users) | Low-medium: each removal can break transitive users; fixed by include-what-you-use, one header at a time |
| 3 | Cut the widest project headers: forward-declare in `rhi/types.hpp` users (95 header includers), narrow `style/cascade.hpp` (40 includers that mostly need type names), keep `scene/node_identity.hpp` from pulling `style/symbol.hpp` | Fewer TUs rebuilt per edit (each of the ten headers above 25% rebuilds 760-1300 TUs); in time, a few percent. Incremental-build benefit is the larger one | Medium: API churn in public headers (public-api baseline), needs forward-declaration discipline |
| 4 | Fix the slow TU bodies once B1 names the cause (split 12 files, hoist string building out of templates, `std::format` to a small non-template helper) | Up to 150-200 s of CPU (about 5%) and, more important, they sit on the critical path of every codegen and lowering test | Low per file; needs tests to stay green |
| 5 | Third-party single TUs at `-O1`/`-O2` (harfbuzz.cc 110 s) | Up to the 110 s (3%) at `-O1` if B3 shows the saving; text goldens decide safety | Low-medium: shaping output must stay byte-identical (golden tests) and runtime shaping speed may drop |
| 6 | ccache: raise the hit rate from 63% (warm shared cache, `CCACHE_BASEDIR` already available, direct mode, remote storage for CI, `pch_defines,time_macros` if PCH lands) | Each hit point is about 35 s of CPU; going to 80% would save about 17% of a repeat build | Low; keep the cache keys free of absolute paths and timestamps |
| 7 | Faster linker (`-fuse-ld=lld` or `mold`) | Link is 108 s of 3614 s total; at best 3% of CPU, but a faster inner loop for test executables | Low; the Windows lane keeps its own linker |
| 8 | Unity build for src libraries (batches of 4-8) | 5-15% on small TUs, but it hides ODR and anonymous-namespace clashes and ruins ccache granularity | Medium-high; do last or not at all |

Suggested order: run Phase B first, do 1 and 2 together because both cut
the same repeated std parse, then 4 from the trace, 5 if goldens agree, 3 as steady refactoring.

## How to refresh

```text
python scripts/include_fanin.py --json build-time-fanin.json > build-time-fanin.md
python -B -m unittest scripts/tests/test_include_fanin.py scripts/tests/test_trace_summary.py
```

The numbers above are for main at 5e99bc3d and change as the tree changes; regenerate instead of
editing tables by hand.

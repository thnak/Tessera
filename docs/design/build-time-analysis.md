# Build-time analysis

Status: measurement note. Phase A (include graph, no build), Phase B (time trace, PCH trial, third-party
flags) and Phase C (the shared PCH on every first-party target, whole-build numbers; below) are **done**. The
product change is the CMake option `TESSERA_PRECOMPILE_STD_HEADERS`
([`cmake/PrecompileStdHeaders.cmake`](../../cmake/PrecompileStdHeaders.cmake)): default **ON** for native host
builds, **OFF** when cross-compiling, for mobile and wasm, and explicitly in the `asan`, `tsan`, `msan`,
`cfi` and wasm presets. With it OFF the build is what it was.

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
- [`scripts/include_reach.py`](../../scripts/include_reach.py): per-header reach (the translation units a header
  edit rebuilds) with a budget, [`scripts/include_reach_budget.json`](../../scripts/include_reach_budget.json), checked
  by the `include-reach` gate of `scripts/gates.py`. `python scripts/include_reach.py --top 60` prints the worst
  headers, `--update` rewrites the budget. Tests: [`scripts/tests/test_include_reach.py`](../../scripts/tests/test_include_reach.py).
  The first diet it drove: [`header-reach-2026-12-19.md`](../architecture/implementation-log/header-reach-2026-12-19.md).
- [`scripts/check_style_consumers.py`](../../scripts/check_style_consumers.py): the `style-consumers` gate; no target
  links the `tessera_style` umbrella (allowlist: [`scripts/style_consumers_allow.txt`](../../scripts/style_consumers_allow.txt)),
  so a style-area edit relinks only the executables that call that area. Numbers:
  [`style-consumers-2026-12-19.md`](../architecture/implementation-log/style-consumers-2026-12-19.md).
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
| `include/tessera/foundation/value/symbol.hpp` | 1005 | 33.6 | 68 |
| `include/tessera/ui/style/syntax/parser.hpp` | 821 | 27.4 | 53 |
| `include/tessera/foundation/value/property_id.hpp` | 804 | 26.9 | 80 |
| `include/tessera/ui/style/selector/selector.hpp` | 788 | 26.3 | 127 |
| `include/tessera/ui/style/query/style_environment.hpp` | 779 | 26.0 | 92 |
| `include/tessera/ui/style/properties/cascade.hpp` | 776 | 25.9 | 451 |
| `include/tessera/ui/style/computed/style_defaults.hpp` | 776 | 25.9 | 96 |
| `include/tessera/foundation/value/style_value.hpp` | 776 | 25.9 | 57 |
| `include/tessera/hal/geometry.hpp` | 765 | 25.6 | 30 |
| `include/tessera/ui/scene/node_types.hpp` | 756 | 25.3 | 76 |

The full top 40, the size-weighted top 40 and the per-TU volume list come from the script. The
size-weighted leaders are `rhi/types.hpp` (about 590k line-includes), `style/properties/cascade.hpp`,
`rhi/device.hpp`, `scene/paint_data.hpp`, `scene/node.hpp`, `paint/paint_sink.hpp`,
`paint/paint_cache.hpp` and `hal/window.hpp`.

How they get everywhere (direct header includers, from the same graph):

- `cache_line.hpp` is reached through only 9 headers, among them `scene/node.hpp`, `ui/input.hpp`,
  `style/syntax/parser.hpp` and `gpu/vertex2d.hpp`; it is tiny, so its cost is the include edge it rides, not its
  own parse.
- `rhi/types.hpp` has 95 header includers, including `rhi/device.hpp`, the whole `gpu/` family and
  `app/window.hpp`. Anything that only needs a handle or enum name pays for 474 lines and `<cmath>`.
- `style/properties/cascade.hpp` (451 lines) has 40 header includers (layout engine, paint caches, animation,
  accessibility tree, dormancy). Most of them need a computed-style type name, not the cascade.
- `foundation/value/symbol.hpp` rides in through `scene/node_identity.hpp`, so every file that touches a scene node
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
| `<map>` | 42 (`style/properties/cascade.hpp`, paint caches, `appfw/`) |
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
| `codegen/src/component/emit_base.cpp` | 489 | 20 | 2541 |
| `codegen/src/children/emit_window.cpp` | 477 | 14 | 2056 |
| `codegen/src/forms/emit_forms.cpp` | 475 | 15 | 1878 |
| `codegen/src/nodes/emit_composition.cpp` | 471 | 24 | 2921 |
| `codegen/src/children/emit_dynamic_header.cpp` | 415 | 24 | 2980 |
| `codegen/src/hooks/emit_behaviors.cpp` | 477 | 24 | 2805 |
| `tools/codegen/regenerate.cpp` | 562 | 80 | 5641 |
| `tools/codegen/add_on_resources.cpp` | 307 | 54 | 4285 |

All twelve sit at or around the median reachable volume (2049 lines) or modestly above it; they are 400
to 560 lines each and cost 15 to 20 s, an order of magnitude over a typical TU. So **header parsing is not
what makes them slow**; the body is (heavy inline template use, large string building or
`std::format`/stream chains, big functions in the optimiser). A PCH will not move them; trimming their
own code or splitting them might. Phase B1 (below) settled it.

## Phase B protocol

Run on the Linux box with `nice -n 19 taskset -c 16-27`, at most `-j4`, in a fresh directory, measuring
CPU seconds (`/usr/bin/time` user+sys), never wall time. Clang 21.1 and GCC 15 (libstdc++ 15), Release
(`-O3 -DNDEBUG -std=c++23`), preset `ci` with `TESSERA_BUILD_VULKAN=OFF` and the compiler cache off.

1. **B1, time trace.** The compile command of each slow TU from `compile_commands.json` plus
   `-ftime-trace -ftime-trace-granularity=500`, then `python scripts/trace_summary.py <json files> --top 15`.
2. **B2, PCH trial.** `target_precompile_headers` of the std set on `tessera_lowering_core` and
   `tessera_codegen`. For one measurement, delete the two targets' objects (and PCH files) and rebuild
   only them with `ninja -j4 tessera_lowering_core tessera_codegen`, dependencies already built; that is
   141 compile steps. Then a sample of 215 ordinary TUs (every 20th `.cpp` of `src/`, `tests/`, `tools/`)
   compiled with and without the same PCH, three repetitions, to see the effect outside the two libraries.
3. **B3, third-party flags.** `harfbuzz.cc` with the current flags, `-O2` and `-O1`, 3 runs each.

## Phase B results

`scripts/trace_summary.py` needed a fix first: clang 21 writes each included file ("Source") as an async
begin/end pair instead of a complete event, so the header table came out empty. It now pairs them.

### B1: the slow TUs are not 15-20 s here, and not header-bound

Per TU, CPU seconds of one compile, Clang 21 `-O3`, ms from the trace:

| TU | Clang CPU s | GCC 15 CPU s | Frontend | Backend (optimiser+codegen) | Header parse ("Source", inclusive) | Class+function instantiation |
|---|---|---|---|---|---|---|
| `module_lowering` | 7.1 | 6.3 | 3644 | 3404 | 2169 | 2549 |
| `binding_lowering` | 3.7 | 5.6 | 2384 | 1284 | 1718 | 1338 |
| `hook_lowering` | 3.7 | 5.3 | 2271 | 1372 | 1719 | 1271 |
| `node_lowering` | 4.2 | 4.7 | 2778 | 1441 | 2139 | 1810 |
| `emit_base` | 3.2 | 4.7 | 1556 | 1677 | 1269 | 650 |
| `emit_window` | 3.8 | 4.4 | 1259 | 2512 | 1145 | 496 |
| `emit_forms` | 3.4 | 3.9 | 1211 | 2192 | 1094 | 457 |
| `emit_composition` | 2.6 | 4.3 | 1532 | 1093 | 1302 | 649 |
| `emit_dynamic_header` | 3.0 | 4.0 | 1286 | 1735 | 1160 | 547 |
| `emit_behaviors` | 3.2 | 4.3 | 1562 | 1608 | 1294 | 672 |
| Sum / share | 37.9 | | 51.5% | 48.5% | | |

(`tools/codegen/{regenerate,add_on_resources}.cpp` were not traced; the build in this run never reaches them.)

- **The 15-20 s of the original log does not reproduce.** On an idle slice of the box these ten TUs cost
  2.6 to 7.1 s each, 38 s together, about **1%** of the 3506 s compile CPU, not the 9% the original numbers
  implied. The original figures were probably wall time on a loaded box. They stay the slowest project TUs,
  but they are a rounding error of the total; the long tail is the cost.
- **Frontend and backend are about equal** (51.5% / 48.5%). `emit_window`, `emit_forms` and
  `emit_base` are backend-dominated (50 to 66% of their time): big straight-line emitter functions
  that `-O3` inlines and optimises (`emit_window_sync` 711 ms, `emit_form_source` 688 ms,
  `emit_generated_base` 400 ms in the optimiser alone). The `*_lowering` TUs are frontend-dominated
  (60%): `module_lowering` instantiates 1433 `std::vector`, `std::span`, `std::reverse_iterator` and
  `std::common_reference` (the C++20 ranges machinery) bodies, 2.5 s of its 3.6 s frontend.
- **Header parse is a third to a half of the frontend** and is the same std set everywhere: 1.1 to 2.2 s
  per TU of "Source" time, led by `<ios>` (35 ms per TU on average), `bits/ranges_algo.h`,
  `<variant>`, `stl_algo.h`, `char_traits.h`, `basic_string.h`, `stl_tree.h`. Project headers do
  not show among the leaders. That is what a PCH removes.
- **`std::format`, streams, `std::function`: 0 ms.** No instantiation of those families appears in any of
  the ten traces; `std::map/set` is 182 ms in total and `variant/optional` 201 ms. The instantiation cost
  is `std::string` (1797 ms over 2075 instantiations) and `std::vector` (1455 ms over 1881). The
  recommendation to move `std::format` out of templates (row 4 below) has nothing to fix in these files.

### B2: the PCH is worth it

CPU seconds to rebuild the objects of `tessera_lowering_core` and `tessera_codegen` (141 steps), cold,
three runs, Clang 21, `-j4`:

| Variant | Run 1 | Run 2 | Run 3 | Mean | Spread | vs none |
|---|---|---|---|---|---|---|
| no PCH | 337.3 | 336.2 | 348.4 | 340.6 | 12.2 (3.6%) | |
| PCH, one per target (2 PCH builds) | 230.3 | 228.5 | 227.2 | 228.7 | 3.1 | **-32.9%** |
| PCH, `tessera_codegen` reuses `tessera_lowering_core`'s (the option as merged, PCH rebuilt every run) | 227.0 | 241.5 | 236.4 | 235.0 | 14.5 | **-31.0%** |

GCC 15, same two targets, two runs each: no PCH 408.9 and 400.7 (mean 404.8), PCH 338.2 and 338.7 (mean
338.5): **-16.4%**. GCC's PCH helps about half as much as Clang's (not investigated why).

The PCH itself (Clang, 9.4 MB) costs about **1.0 s** of CPU (0.93 to 1.01) to build. The std set costs
about 0.56 s of CPU per TU at `-O3`, so a PCH pays back from the second TU of a target. A target that
cannot reuse another's PCH and has one or two TUs loses by building its own, which is why the helper
adds no PCH at all when a `REUSE_FROM` request finds different compile flags.

**Beyond the two libraries.** 215 ordinary TUs (every 20th of `src/`, `tests/`, `tools/`, 22 flag
groups, compiled with the same std PCH or none; PCH builds not counted, they are shared in the real
option) sum to 756.4, 761.0, 760.2 s without PCH and 626.8, 626.0, 651.8 s with: **-17.1%, -17.7%,
-14.3%**, about 0.58 s per TU. Applied to the 3506 s of the guibench compile CPU that is on the order of
**500 to 600 s**, well over the 5% bar, **provided every target shares one PCH through `REUSE_FROM`**
(about 1 s per owner, not per test executable: the repo has about 1500 test TUs in many executables). When this was measured only the two
compiler libraries opted in, which is 31% of their 341 s, about 100 s (3%) of a guibench build. Phase C below opts every first-party target in
automatically and measures the whole build.

**ccache** (4.12.3, a private cache directory, the same two targets, objects deleted and rebuilt):

| Run | CPU s |
|---|---|
| PCH on, `CCACHE_SLOPPINESS=pch_defines,time_macros`, second run (all hits) | 3.1, 3.3, 3.0 |
| PCH on, no sloppiness | 241.2, 240.1 (every PCH-using compile is "uncacheable": no hit at all) |
| PCH off, second run (all hits) | 1.3, 1.3, 1.2 |

So with a PCH the sloppiness is mandatory, and with it a second run costs about 3 s instead of 1.3 s (the
two PCH files, 9 MB each, are copied from the cache). `PrecompileStdHeaders.cmake` prints a status
line saying so when ccache is the launcher. The MSVC (`/Yu /Fp`) and sccache paths were **not run** here; sccache is
reported not to cache PCH-using MSVC compiles, so a Windows lane on sccache should keep the option OFF
until measured.

### B3: third-party flags, harfbuzz.cc

One compile of `harfbuzz.cc` (Clang 21, `-std=c++11 -fno-rtti -fno-exceptions`), CPU seconds, 3 runs:

| Flags | Run 1 | Run 2 | Run 3 | Mean | Object size |
|---|---|---|---|---|---|
| `-O3` (current) | 38.9 | 38.9 | 38.3 | 38.7 | 2,046,744 B |
| `-O2` | 36.0 | 36.9 | 36.8 | 36.6 | 1,947,648 B |
| `-O1` | 31.7 | 31.9 | 31.7 | 31.8 | 1,976,856 B |

`-O1` saves 6.9 s (18%), which is **0.2%** of the 3506 s. The 110 s of the original log does not
reproduce either (38.7 s at the current flags on this box). It is not worth a per-source override plus a
shaping-speed and golden re-verification, so **no override was added** and the goldens were not rerun;
the third-party sources were not touched.

### Results summary

| Measurement | Result |
|---|---|
| B1 frontend vs backend, per slow TU | table above: 51.5% / 48.5% overall, 2.6 to 7.1 s per TU on Clang 21 |
| B1 top headers / instantiations | headers 1.1-2.2 s per TU (`<ios>`, ranges, `<variant>`, string); instantiation led by `std::string` 1.8 s, `std::vector` 1.5 s over 10 TUs; `std::format`/streams 0 |
| B2 cold CPU s, two libraries, with and without PCH | 340.6 without; 228.7 / 235.0 with (-33% / -31%); GCC 404.8 / 338.5 (-16%) |
| B2 sample of 215 ordinary TUs | -17.1%, -17.7%, -14.3% |
| C whole libs build, CPU s best of 3, PCH off vs on | GCC 3322 vs 2720 (-18.1%); Clang 3717 vs 2462 (-33.8%); MSVC 5503 vs 4420 (-19.7%) |
| C incremental edit of `cache_line.hpp` | GCC 1270 vs 1018-1133 CPU s; second PCH tier with project headers rebuilds 1550 of 1998 steps, not kept |
| B2 second-run ccache effect | 3.0-3.3 s with `pch_defines,time_macros`; no hit without; 1.2-1.3 s with no PCH |
| B3 harfbuzz.cc CPU s | 38.7 at `-O3`, 36.6 at `-O2`, 31.8 at `-O1` (0.2% of compile CPU), no override added |

## Phase C: one shared PCH per flag group on every target

`tessera_apply_std_precompiled_headers()` runs once at the end of the root `CMakeLists.txt`. It walks every
first-party target (library or executable, `third_party/` excluded), computes a flag identity (compile
options, the definitions the standard library reads, `CXX_STANDARD`, PIC, runtime, plus what the target inherits
through `target_link_libraries`), builds **one** PCH per identity in a small OBJECT library that holds an
empty source (`cmake/tessera_std_pch.cpp`), and makes every target of that identity reuse it with
`REUSE_FROM`. A new target needs no line. Skipped: a target with its own PCH, `UNITY_BUILD`, no C++ source, or
a C/Objective-C/assembly source (CMake would want that language's PCH from the owner too), and a target with
the `TESSERA_NO_STD_PCH` property.

How many groups: GCC and Clang accept a PCH under extra `-D` options as long as the PCH does not use them, so
only the definitions the standard library itself reads (leading underscore, `NDEBUG`, `NOMINMAX`,
`UNICODE`, `WIN32*`) count. That makes **1 group, 1545 targets** on Linux, **3 groups, 130 targets** for the wasm
preset, and 126 groups on MSVC, which rejects a PCH under differing `/D` and so keys on every definition (most
groups there hold a few test executables each; a group still builds its PCH only once).

### Whole-build measurements

Linux box (28 threads, shared with other agents; the build is pinned to 8 threads of it, `nice 19`, `-j8`).
Target set "libs": every static library of the tree, 1996 steps (1998 with the PCH owner), the size of a
guibench build. CPU seconds are user plus sys of the whole `ninja` process tree, cold (`ninja -t clean` first), no
compiler cache. The box load average was 8 to 27 during the runs and the pinned threads are SMT siblings of
threads other agents used, so a run can be inflated by contention (its wall time shows it); **the lowest run is
the best estimate, every run is listed**.

| Compiler | Variant | Run 1 | Run 2 | Run 3 | Best | vs OFF (best) |
|---|---|---|---|---|---|---|
| GCC 15.2 | PCH OFF | 3456.7 | 3322.4 | 3323.8 | 3322.4 | |
| GCC 15.2 | PCH ON | 2719.8 | 2720.1 | 4161.8 (wall 798 s: contended) | 2719.8 | **-18.1%** |
| Clang 21.1 | PCH OFF | 3716.9 | 5083.3 (wall 911 s: contended) | | 3716.9 | |
| Clang 21.1 | PCH ON | 2462.0 | 3260.5 (wall 637 s) | 3715.1 (wall 483 s) | 2462.0 | **-33.8%** |
| MSVC 19.52 (Windows, `-j6`, Ninja) | PCH OFF | 5502.6 | 5949.2 | 5828.0 | 5502.6 | |
| MSVC 19.52 | PCH ON | 4420.0 | 4474.2 | 4868.8 | 4420.0 | **-19.7%** (means 5759.9 and 4587.7: -20.4%) |

The MSVC build compiled on 6 threads with a job-object CPU counter (user+sys of every process in the build);
two targets fail identically with and without PCH on current main (`vulkan_texture.cpp`, `telemetry.cpp`; the
build ran with `-k 0`, so the sets are equal). The clang trees were built with `-Wno-invalid-offsetof` and
`TESSERA_WARNINGS_AS_ERRORS=OFF`: main currently has clang-only warnings (`layout_retained_groups.hpp`,
`stock_chart_scene.cpp`); the GCC builds ran with `-Werror`. GCC's saving is about half of Clang's, as in B2.
Object files, PCH off against on, all 1829 objects of the GCC ccache trees: 1821 are byte-identical and the other 8
have the same section sizes and differ only in the order the compiler emitted inline (COMDAT) functions. So the PCH
changes no code, but not every object byte, which is why the `release` preset (reproducible shipping binaries, ADR-009)
stays OFF.

**Incremental edit** of the most included header (`touch include/tessera/detail/cache_line.hpp`, 581 steps
rebuilt in the libs set):

| Compiler | PCH OFF | PCH ON (std only) | Std plus project-header PCH |
|---|---|---|---|
| GCC 15.2 (runs 2, 3, CPU s) | 1270.2, 1272.2 | 1018.4, 1133.0 | |
| Clang 21.1 (runs 1, 2, CPU s) | | 1149.2, 1670.6 | 2030.9, 2644.5 (1550 steps) |

**Second PCH tier, project headers: not kept.** A PCH holding the std set plus `detail/cache_line.hpp`,
`rhi/types.hpp`, `foundation/value/symbol.hpp`, `style/properties/cascade.hpp` and `scene/node.hpp` (Clang, libs set, one cold run)
cost 2308 CPU s against 2462 for the std-only PCH, about 6% less, inside the noise of this box. But every
translation unit then depends on the PCH, so touching `cache_line.hpp` rebuilt 1550 of 1998 steps instead of
581 and cost 1.6 to 1.8 times the CPU of the std-only variant. The project headers parse much faster than the standard library, which is why the gain is small, and a tier whose every
edit rebuilds the whole tree is the wrong trade. The PCH stays standard-headers-only
(`cmake/tessera_std_pch.hpp`), as [code-style.md](../guides/code-style.md) already asks.

### ccache

ccache 4.12.3 with a private cache directory, GCC 15, the libs set, configured with
`TESSERA_USE_COMPILER_CACHE=ON`: the CMake launcher now sets `CCACHE_SLOPPINESS=pch_defines,time_macros` itself
(`cmake/CompilerCache.cmake`; the CI ccache action exports it as well), so nothing has to be configured by hand.

| Build (CPU s, user+sys) | PCH OFF | PCH ON |
|---|---|---|
| Cold cache (every compile a miss; both runs on a loaded box) | 4918.3 (wall 622 s) | 4109.0 (wall 520 s), -16.5% |
| Warm cache (every compile a hit) | 26.5 (wall 3.8 s), 1829 of 1829 hits | 56.8 (wall 7.5 s), 1831 of 1831 hits |

With the PCH on the warm build still hits every compile; it costs about 30 s more CPU because ccache hashes the
PCH for each PCH-using compile. That is 1% of the cold build and far below what a single changed header costs.
Without sloppiness no PCH compile would hit (B2), which is why the launcher sets it.

### Verification

- Linux, GCC 15, `-Werror`, Release, `TESSERA_PRECOMPILE_STD_HEADERS=ON`, the whole tree (7689 steps, tests, samples,
  tools, PoCs): builds with no failure; `ctest -j8` (lavapipe): **100% passed, 0 failed of 1467** tests (the
  gallery, CPU and GPU goldens included, so the goldens are unchanged).
- Windows, MSVC 19.52, Ninja, option ON, compiler cache OFF: the libs set builds (the two targets that fail on
  current main fail the same way without the PCH); the CI contract targets (six golden executables and
  `static_runtime_probe`) build and pass `ctest` 7 of 7.
- Wasm: the `wasm-webgpu` preset configures with the option ON (130 targets, 3 flag groups) and a library
  built with it (`tessera_css_module`). macOS, iOS and Android were not run: their presets keep the option OFF,
  Objective-C++ targets are skipped by the language rule, and the Clang path is the one measured on Linux.
- Linux Clang 21: the libs set builds with the option ON (the clang trees ran with warnings not fatal, see above).

### Missing-include hygiene

A PCH hides a missing standard include. Three guards: (1) the new job `header-self-containment` in
`linux.yml` compiles each of the 745 headers under `include/` alone, with no PCH
([`scripts/check_header_self_contained.py`](../../scripts/check_header_self_contained.py)): it found no missing standard
include, only five headers that are not standalone by design (the four `node_*_api_inl.hpp` halves that
`node.hpp` includes after `Node` is complete, and `node_metadata_api.hpp`, which relies on `node.hpp`'s forward
declarations); they are listed in `scripts/header_self_containment_skip.txt`. (2) The Windows lane keeps
building without a PCH: with MSVC and a compiler cache the option turns itself off (see below), so that lane
compiles every source against MSVC's own standard library with nothing pre-included. (3) `release`, `asan`,
`tsan`, `msan`, `minimal` and the nightly sanitizer lanes keep the option OFF.

### Why MSVC with a compiler cache keeps the PCH off

`sccache` reports every MSVC compile that uses a PCH as non-cacheable (`/Fp` 216 of 261 requests, `/Yc` 2): the
second run of a 2-library build hit the cache for only the 43 compiles that do not use the PCH. A PCH that
saves 20% of a cold build but defeats a warm cache is a loss for the lane that lives on the cache, so
`tessera_apply_std_precompiled_headers()` returns early, with a status line, when the compiler is MSVC, a launcher
is set and the generator is not Visual Studio (those ignore launchers). Configure with
`-DTESSERA_USE_COMPILER_CACHE=OFF` to keep the PCH on MSVC (the numbers above). The Windows CI lane uses ccache
and therefore builds without it.

## Duplicate compilation (2026-12-16)

The phases above measured the library set. The whole tree tells a different story: a cold MSVC 19.52
Release build on the owner's Windows machine (Ninja, sccache, `build/ninja-msvc-rel/.ninja_log` of
2026-12-15, before commit 427c956) spent **44,865 CPU seconds compiling**, and the time sat in two
directories that hold almost no library code:

| Where | Objects | Compile CPU s | Share |
|---|---|---|---|
| `src/compiler/codegen` (tests and preview tools) | 2348 | 20,070 | 44.7% |
| `samples/gallery` (app and runtime tests) | 2574 | 11,478 | 25.6% |
| everything in `src/ui`, `src/app`, `src/rendering` together | | | under 10% |
| linking 1491 executables | | 1,098 | 1.8% (median 0.5 s per executable) |

The cause was one translation unit compiled by many targets: tests listed another target's sources
instead of linking it. The `tools/codegen` scene preview sources were compiled up to 42 times
(17,433 s), and the 170 generated gallery components 15 times (10,652 s). Commit 427c956 moved the
scene preview and canvas session sources into libraries; on `main` after it the configured tree
still had **305 sources compiled by more than one target, 3,159 redundant compiles** (7,205 compile
commands for 4,046 distinct units).

What changed:

- `tools/codegen` units are libraries: `tessera_codegen_project`, `tessera_codegen_driver`,
  `tessera_codegen_diagnose`, `tessera_scene_frame_paint`, `tessera_css_diagnostics_report`,
  `tessera_canvas_report_core`, `tessera_wasm_project_stage`, `tessera_wasm_canvas_support`. The
  driver links `tessera_lowering_core` only, so the CLI adds the generated registry and the library
  IR generator the bootstrap one, as before.
- The gallery's generated pages are one OBJECT library (`gallery_pages`) and its resources another
  (`gallery_resources`); OBJECT keeps every generated object in every executable, as when the sources
  were listed there.
- Test-only shared units are libraries (`tessera_test_ir_samples`, `codegen_base_sample`).
- [`scripts/check_duplicate_sources.py`](../../scripts/check_duplicate_sources.py) reads
  `compile_commands.json` and fails when a first-party source is compiled by two targets; the Linux
  lane runs it right after configure. Intentional cases (ISA-off variant libraries, pure translation
  units a test builds without its platform library, fixtures built against different generated
  headers) are listed with a reason in `scripts/duplicate_sources_allow.txt`.
- Tests are declared with `tessera_add_test_executable()` ([`cmake/TesseraTesting.cmake`](../../cmake/TesseraTesting.cmake));
  `tessera_codegen_test()` is gone. 600 canonical test blocks were converted mechanically; the
  configured tree is identical before and after the conversion (every compile command, every link
  line and all 1,697 ctest entries compared).

Result on the configured Linux tree: 4,078 compile commands instead of 7,205; 30 duplicate sources
remain, all in the allow list, 40 compiles in total. The CPU saved is not re-measured on Windows
yet; the estimate from the log above is about 12,500 CPU seconds, roughly 40% of the compile time
left after 427c956. Re-measure with the owner's `.ninja_log` after the next cold build.

## Phase D: generated-component PCH (issue #1893)

Issue #1893 asks where the compile cost of generated user code goes. Baseline on the gallery, Clang 21
`-O3`, Linux x86-64, 28 cores, from scratch with the compiler cache disabled:

| Measurement | Value |
|---|---|
| `WaveCPage.tsx` → `WaveCPage.g.hpp` | 411 → 5,878 lines |
| Generated headers (`*.g.hpp`, 190 files) | 183,448 lines |
| The 190 generated page TUs | 1,570 s CPU / 62.3 s wall |
| `WaveCPage.cpp` alone | 28.5 s, 0.7 MB object |
| All 190 objects | 15.3 MB |
| `gallery` binary | 19.3 MB |
| `WaveCPage.cpp` trace | frontend 12.3 s (41%) / backend 17.7 s (59%); `ModuleInlinerWrapperPass` 13.5 s |
| Empty TU including only `WaveCPage.hpp` | 7.5 s (std 1.7 s, framework 2.9 s, 20 sibling bases about 3 s) |

Emptying single generated functions in a copy of the header measured `build` 2.4 s, `apply_props` 2.0 s,
`apply_state` 1.0 s and `snapshot_state` 0.8 s (all four together 5.1 s, -18%); the rest is the include
floor plus instantiating the component. With an average cost of 8.3 s per page TU and a 7.5 s floor,
the shared include set — not any one function — is the broad lever for typical components.

The Phase 0 data-driven emitter (ADR-149; now [data-driven-components.md](data-driven-components.md)) replaces a static
View/Text subtree with one constexpr row table: on the gallery closure that is 6 nodes in 4 of 42
components (WaveCPage 1 of 88, Countdown 0 of 29), with TU time and object size unchanged. Static
node construction cannot reach `build`'s child calls or `apply_props`, where the seconds are.

The product change is `tessera_precompile_component_headers(<target>)`
([`cmake/tessera_component_pch.cmake`](../../cmake/tessera_component_pch.cmake), header
[`cmake/tessera_component_pch.hpp`](../../cmake/tessera_component_pch.hpp), option
`TESSERA_PRECOMPILE_COMPONENT_HEADERS`, default ON). It precompiles the framework and standard headers
every generated base includes, once per target, and the gallery's `gallery_pages` opts in.
`tessera_add_app()` and `tessera_add_component_library()` apply it to the app's amalgamation target,
and the SDK installs the module and header next to `TesseraApp.cmake` so an installed project gets
the same behaviour; `-DTESSERA_PRECOMPILE_COMPONENT_HEADERS=OFF` turns it off.

| Measurement | No PCH | Component PCH |
|---|---|---|
| 190 generated page TUs, CPU | 1,570 s | **593 s (-62%)** |
| 190 generated page TUs, wall | 62.3 s | **40.5 s (-35%)** |
| `WaveCPage.cpp` | 28.3 s | 26.5 s |
| Typical component (`PinInput.cpp`) | 5.9 s | 3.9 s (-34%) |
| PCH build | — | 2.9 s |

Deliberately per target and never shared with `REUSE_FROM`: the header pulls project headers, which
read project macros, so the std PCH's flag-identity filter would be wrong. Every header in the set is
already included by every generated page TU, so an edit to one rebuilds the same files as before; the
tree-wide project-header tier that Phase C dropped stays dropped.

A second, narrower change: a constant value prop (a literal, 145 of `WaveCPage`'s 156 prop blocks)
is now written once behind a bound flag instead of re-hashing on every pass (`emit_props.cpp`).
`WaveCPage.g.hpp` falls from 5,878 to 5,507 lines, `apply_props` from 2,155 to 1,782, and that TU
from 27.0 s to 24.8 s (-8%); the 190-TU gallery total is flat within noise (593 s to 589 s CPU),
because most components are prop-light.

Two further measurements bound what is left. The 4.6 s floor with the PCH is sibling headers and
declarations; the other ~22 s of `WaveCPage` is its own instantiation and inlining. Lowering the
LLVM inline threshold on that TU (`-mllvm -inline-threshold=100`) compiles it in 21.9 s (-19%) and
`=50` in 20.9 s (-23%) with a slightly larger object, but that trades runtime code quality for build
time and needs a benchmark before it becomes a flag. `-O2` instead of `-O3` saves only 5%.

### Cross-framework yardstick: a minimal GPUI app

To judge whether the remaining cost matters, a minimal Rust [GPUI](https://gpui.rs) app (`gpui 0.3.0`,
241 crates, rustc 1.103.0-nightly) was built beside the minimal Tessera consumer
(`tests/consume/minimal` through FetchContent, so the framework and the codegen compiler are compiled
too). Same machine (28 cores, Linux), Release, cold, no compiler cache:

| | GPUI minimal | Tessera minimal, from source |
|---|---|---|
| Cold wall | 46.9 s | 132.0 s |
| Cold CPU | 722 s | 3,154 s |
| Build directory | 400 MB | 483 MB |
| One-file UI edit, rebuild | 0.39 s | 1.16 s (unchanged save 0.11 s) |

Caveats: Tessera also builds `tessera_codegen` while Rust ships its tools prebuilt; against an
installed SDK this is just the app build, and the 2.8x wall gap is the framework build, not the loop.

The comparison also exposed a build-correctness bug in `tessera_add_app()`: with only the
amalgamation declared, an edit that changed a generated header but not the amalgamation left the app
stale for one build. Generated files are now rule byproducts and sources order-only depend on a
stamp, so one build applies an edit and an unchanged save recompiles nothing.

### Framework build: the standard-header PCH as the default

The same from-source framework build (the minimal app through FetchContent, so every framework and
compiler library is compiled; 1,177 steps) was then measured with the standard-header PCH on:
**132.0 -> 108.9 s wall (-17.5%) and 3,154 -> 2,549 s CPU (-19.2%)**, matching Phase B's whole-libs
result. The option now defaults ON for native host builds; cross-compiled, mobile and wasm toolchains
keep their previous behaviour, and the sanitizer/wasm presets set it OFF for their custom std libs.

That build's profile is the compiler stack (analyzer, lowering, codegen, IR and rules are 60% of edge
time), with a 14 s slowest TU, so the broad PCH move was the right first lever.

Header work beyond the PCH was kept only for reach: extending the std PCH with the heavy set nearly
doubled it (52 -> 99 MB) and regressed the build to 125.9 s / 2,967 s CPU, so it was reverted. Five
unused heavy includes, the `rhi/geometry.hpp` split and dropping `computed_style.hpp` from six TUs
were neutral, and they stay for reach: a `rhi/types.hpp` edit rebuilds 1,399 TUs instead of 1,802.

### Toolchain: Clang builds the compiler stack about a quarter faster

GCC 15 and Clang 21 on the same from-source framework build (PCH on, cache off, 28 cores): **GCC
108.6 s wall / 2,549 s CPU, Clang 80.7 s / 1,875 s — 26% less**. GCC's `-ftime-report` on
`binding_lowering.cpp` puts 71% of its 5.36 s in callgraph expansion (RTL codegen) against 3.07 s for
Clang, and parsing is only 14%, so headers are not the compiler-stack lever. The Clang- and GCC-built
`tessera_codegen` produced byte-identical output for a 183-file workload; the gating Linux lane now
builds with `ci-clang`, and `dev-clang`/`release-clang` keep Clang one line away.

Two Clang portability findings: `emit_common.cpp` used `std::find` without `<algorithm>` (fixed), and
`PinInput.g.hpp` tripped `-Wreturn-stack-address` (fixed: a hoisted conditional now returns by value
because one branch can own a `std::string`). Clang also rejects the shared std PCH in `harfbuzz.cc`,
which compiles itself with `-fno-exceptions`; that target now opts out with `TESSERA_NO_STD_PCH`.

### Compiler-stack build choices: out-of-line destructors and `-O2`

`ir::Expr`, `ir::Component`, `ir::Node`, `jsx::Expr`, `jsx::JsxNode` and `jsx::TypeNode` own
`vector<Self>` children, so their implicit destructors are recursive and every owning unit emitted a
weak copy (`nm -S -C` found over a hundred); defining each once in `ir.cpp` / `ast.cpp` took the
framework build 108.6 -> 103.9 s wall / 2,673 -> 2,565 s CPU (-4%). Building the compiler libraries at
`-O2` (`TESSERA_FAST_COMPILER_BUILD`, default ON; the runtime targets under `src/compiler` and every
generated app keep `-O3`) saved a further 12.6% (103.9 -> 91.1 s / 2,565 -> 2,247 s CPU), with
byte-identical codegen output and an unchanged compiler runtime (0.06-0.08 s on a 250-file corpus).

## Ranked recommendation

Percentages are of 3506 s compile CPU. "Measured" marks Phase B numbers; the rest are still expectations.

| # | Change | Saving | Risk |
|---|---|---|---|
| 1 | Shared std PCH (`TESSERA_PRECOMPILE_STD_HEADERS`, one PCH per flag group, every first-party target, ON by default on native host builds) | **Measured, whole libs build (1996 steps)**: GCC 15 -18.1%, Clang 21 -33.8%, MSVC -19.7% CPU, cold; incremental edit of `cache_line.hpp` about -15% (GCC); 1821 of 1829 GCC objects byte-identical, the rest differ in function order only. A project-header second tier was measured and dropped (rebuilds 1550 of 1998 steps per edit) | Low: no source change; ccache needs sloppiness (set by the CMake launcher and the CI action); MSVC with a compiler cache stays OFF (sccache cannot cache MSVC PCH compiles) |
| 2 | Stop including heavy std headers from headers: `<functional>` (105 headers), `<map>` (42), `<unordered_map>` (38), `<iostream>` (51, mainly test support) | `<iostream>` costs about 0.68 s CPU per TU and 1084 test files include it directly (about 735 s of CPU); the fix is a light test output header (test-err-stream work) or adding `<iostream>` to a test-only PCH. Overlaps with 1: a PCH that holds `<iostream>` hides most of that cost | Low-medium |
| 3 | Cut the widest project headers (`rhi/types.hpp`, `style/properties/cascade.hpp`, `scene/node_identity.hpp`) | Fewer TUs rebuilt per edit; in time a few percent; project headers did not appear among the leaders in the traces | Medium: public-API churn |
| 4 | Fix the slow TU bodies | **Measured: not worth it.** The ten TUs are 38 s CPU in total (about 1%), 2.6-7.1 s each, and neither `std::format` nor streams appear in them. Only splitting the backend-heavy emitters (`emit_window`, `emit_forms`) would shorten the critical path, a few seconds | Low |
| 5 | Third-party single TUs at `-O1`/`-O2` | **Measured: not worth it.** harfbuzz.cc 38.7 s to 31.8 s at `-O1` (0.2%); no override added | Low-medium |
| 6 | ccache: raise the hit rate from 63% (warm shared cache, `CCACHE_BASEDIR`, direct mode, remote storage for CI, `pch_defines,time_macros` with row 1) | Each hit point is about 35 s of CPU; going to 80% would save about 17% of a repeat build. A full hit costs 1.2-3.3 s for the two libraries. Across checkouts the PCH defeats it (about 3% hits), so a shared cache turns the PCH off ([code style](../guides/code-style.md#build-cache-friendly-compilation)) | Low |
| 7 | Faster linker (`-fuse-ld=lld` or `mold`) | Link is 108 s of 3614 s total; at best 3%, but faster inner loop for test executables | Done on Linux: `TESSERA_LINKER=auto` (`cmake/Linker.cmake`) picks mold, then lld, then the system linker; CI installs mold. MSVC, Apple and Android keep their linkers |
| 8 | Unity build for src libraries (batches of 4-8) | Row 1 already takes most of the repeated parse; unity adds little on top and hides ODR clashes | Medium-high; not recommended |

Suggested order: row 1 is done (Phase C); next 2, 6, then 3 as steady refactoring; rows 4, 5 and 8 are dropped.

## How to refresh

```text
python scripts/include_fanin.py --json build-time-fanin.json > build-time-fanin.md
python -B -m unittest scripts/tests/test_include_fanin.py scripts/tests/test_trace_summary.py
```

Numbers are for main at 5e99bc3d and drift as the tree changes; regenerate rather than editing by hand.

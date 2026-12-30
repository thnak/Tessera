# Testing strategy

Status: documents the current B1/B2 tests and the target B3/C/D test pyramid (B1-B3 are phases of Big Step B, C and D are Big Steps C and D; see [AGENTS.md Big Steps](../../AGENTS.md#big-steps-group-work-dont-micro-step)). [ADR-009](../../decisions/ADR-009-deterministic-headless-golden-tests.md) (deterministic headless golden tests) is normative
for goldens. Headless automation/agent harness: [`headless-automation-v1.md`](../specs/headless-automation-v1.md);
audits: [`lighthouse-audit-v1.md`](../specs/lighthouse-audit-v1.md).

## 1. Principles

- Tests are deterministic: no wall clock, network, system fonts, or random ids.
- Golden images (reference images, see [glossary](../reference/glossary.md)) come from a software path (lavapipe = Mesa software Vulkan driver, or the CPU rasterizer), never a real GPU.
- Every bug fix gets a regression test.
- Platform behavior is tested with synthetic event scripts, not only real devices.
- Error boundaries ([`error-boundaries-v1.md`](../specs/error-boundaries-v1.md)) are tested with throwing build/update/effect/event/async/fallback cases.
- CI runs the same commands developers run locally.

## 2. Test pyramid

| Layer | What | Runs |
|---|---|---|
| Unit | pure logic, data structures, parsers, codegen goldens, layout math | every CI job |
| Integration | module seams (HAL -> UI -> renderer; HAL = hardware/OS abstraction layer, [`hal.md`](hal.md)) | CI, fake HAL |
| Golden | image + structural report | lavapipe/software |
| Headless automation | scripts/actions/snapshots/traces/audits | null/software/lavapipe |
| Interaction suites | text editing/IME, scroll/gestures, overlays, navigation, forms, a11y | headless + device matrix |
| Platform smoke | window/input/display on real OS | CI/device matrix |
| Performance | frame budgets, allocation counts, cache hit rates | nightly/benchmark |
| Fuzz | parser/CSS/IR/asset decoders | scheduled |

## 3. Current tests

| Test | Covers |
|---|---|
| `codegen_base` | generated `gen::<Component>Base<Self>` shape, golden, determinism; scaffold and the `TESSERA_CG_MISSING_BINDING`/`TESSERA_CG_BINDING_UNUSED` reports |
| `codegen_services` | ADR-050 section 3.1 (AF5) `useService<T>()` lowering: the `attach_services()`/`mount(context)`/`service<T>()` surface, `tests/golden/codegen/services/Inbox.g.hpp`, determinism, and that a component without a requirement emits no service code |
| `codegen_services_runtime` | the resolve-cost gate: `mount(context)` resolves each requirement once, 1 000 accessor reads inside a `FrameScope` add zero lookups (AF1 audit counters) and return the provided instance; `codegen_base_service_undeclared_fails` / `codegen_base_service_not_interface_fails` are the compile-error halves |
| `rhi_null` | null device command stats, buffer round-trip |
| `scene_graph` | world bounds, deep hit testing, capture/target/bubble, stop propagation |
| `scene_dirty` | dirty domains, ancestor aggregation, clear/recompute, setter invalidation |
| `dirty_pass` | pruned collect by domain, parent-first order, clear, node cap |
| `fixed_step` | deterministic accumulator, delta clamp, catch-up cap, time scale |
| `clock` | deterministic manual clock, monotonic advance validation |
| `runtime_loop` | clock-driven steps, one-shot requests, dirty persistence, continuous/on-demand modes |
| `runtime_loop_async` | completion budget, pending wake, callback frame/dirty requests, no-queue path |
| `diagnostics` | frame sampling, totals, full-redraw count, reset, default state |
| `frame_pacer` | uncapped/deadline waits, lateness, cadence reset, validation |
| `async` | cancellation propagation/callbacks, FIFO/nested posting, bounded overflow, skip cancelled, budget |
| `completion_queue` | visible/layout/background priority, FIFO, per-tick budget, cancellation, overflow |
| `input` | bounded queue FIFO/overflow, modifier flags, adjacent-move coalescing |
| `input_dispatch` | pointer mapping, hit-test target, capture/target/bubble, outside/unsupported |
| `input_router` | pointer capture, move/up outside, release on up/cancel, reset, key retention |
| `damage` | clip, overlap/touch merge, margin, cap/full-redraw fallback |
| `redraw_plan` | integer edge rounding, clipping, full-redraw plan, area/scissor-count policy |
| `tokenizer` | CSS tokens, offsets, escapes, strings, numbers, functions, match tokens, ranges |
| `parser` | rule/declaration/at-rule AST, `!important`, custom properties, tolerant recovery |
| `selector` | combinators, attributes, pseudos/functions, robustness, specificity |
| `selector_match` | right-to-left matching, combinators, attributes, state/structural pseudos, index |
| `cascade` | origin/importance/specificity/source order, property normalization, inheritance keywords |
| `compiled_stylesheet` | compile rules, selector list specificity, cascade composition, inheritance, recovery |
| `property_registry` | metadata, box/pair/flex expansion, diagnostics, initial values |
| `media_query` | width/height/resolution, orientation, color scheme, reduced motion, lists/not |
| `keyframes` | from/to/percent offsets, comma selectors, invalid steps |
| `supports` | property/value support, custom properties, not/and/or precedence and nesting |
| `color` | named/hex/rgb/rgba/hsl parsing, format, sRGB interpolation, invalid input |
| `layout` | flex row/column, grow, gap/padding, absolute, percent/min/max, ratio, RTL, wrap, text measure, determinism |
| `layout_cache` | repeated layout hits text cache, same boxes, capacity injection, changed text refetch |
| `text_measure` | stub advance, word wrap, long-word break, newlines, letter spacing, style parsing |
| `text_layout` | wrapped/nowrap lines, long-word breaks, newline paragraphs, spaces, empty |
| `font_metrics` | stub ascent/descent/gap, default/custom baseline + line height, explicit override |
| `text_measure_cache` | key dimensions, LRU eviction, hit/miss stats, invalidate/clear, capacity guards |
| `layout_apply` | id matching, parent-relative bounds, dirty propagation, missing/extra boxes |
| `pixel_snap` | half-up/negative symmetry, scales 1/1.25/2, clamp below 1, joined edges |
| `damage_pass` | Paint/Render filtering, snapped world bounds, merge, DPI scale, cap/full-redraw, overflow |
| `damage_tracker` | old+new bounds, unchanged dirty, prune removed, retention eviction, capacity guard |
| `frame_pipeline` | animation targets -> dirty domains, needs_style/needs_layout, damage/scissor plan, full-redraw normalization, idle skip, invalid config |
| `animation` | linear/unit/discrete interpolation, delay/fill, reverse/alternate, infinite iterations |
| `animation_shorthand` | keyword ordering, comma lists, defaults, two times, directions/fills/play states, invalid specs |
| `animation_longhand` | eight independent lists, cycling, defaults, ms/s and negative delays, infinite/zero, all-or-nothing rejection |
| `animation_start` | timing mapping, delay/fill, reverse final, zero duration, infinite, callback, skip guards |
| `animation_lookup` | exact/case-sensitive name lookup, last duplicate wins, batch starts including paused, missing blocks skipped |
| `animation_pipeline` | parse -> lookup -> start -> tick -> overlay, dirty/wake, multiple animations, fill-forwards final |
| `animation_style` | computed-style longhands, shorthand fallback, longhand precedence, paused starts held, invalid/missing starts nothing, overlay |
| `animation_play_state` | style play-state pause/resume of active names, idempotence, longhand precedence, shorthand fallback, invalid no-op, fills untouched |
| `animation_ensure` | repeated style starts reuse ids, no duplicates, pause update, settled fill skipped, shorthand, invalid/missing no-op |
| `animation_sync` | absent names stop active/fill entries, none clears all, add/remove lifecycle, invalid no-op, case/target isolation |
| `animation_loop` | active ticks request frames, finish requests one final frame, paused/fill/idle do not wake, invalid dt wakes active |
| `animation_runtime` | start/tick/finish, callbacks, stop/clear, target/property stop, wake state, dirty domains |
| `animation_fill` | retained forward/both finals, no wake or repeat callback, overlay persistence, supersession, stop/clear cleanup |
| `animation_callback` | completion callbacks see retained fills, clear/stop removes them, same name/property starts supersede, order preserved |
| `animation_tick_reentrancy` | callback clear drops samples/dirty, sibling stop drops its sample, fill restart returns zero sample, callback start samples at zero |
| `animation_reduced_motion` | opacity clamps to 120 ms, mixed/non-opacity instant, toggle restores full timing, springs snap and retarget immediately |
| `animation_pause` | per-id/target pause/resume, held samples, no completion or wake while paused, invalid dt wake rules |
| `animation_pause_name` | exact target/name pause/resume counts, idempotence, sibling/target isolation, paused-only sleep, fills ignored |
| `animation_state` | const active/settled counts by target/name, paused included, empty/case/unknown zero, cleanup consistency |
| `animation_stop` | target-wide stop count, paused entries removed, other targets preserved, no callbacks, target zero |
| `animation_stop_name` | exact target/name stop, active and retained fills, case sensitivity, siblings preserved, no stopped callback |
| `animation_restart` | active elapsed reset/unpause, retained fill revival, callback repeat, exact name/target isolation |
| `animation_restart_id` | id restart resets active/paused, revives fills with id/property/callback, rejects zero/unknown, others untouched |
| `easing` | linear/presets/bezier identity/steps variants, parser rejection, sampler integration |
| `spring` | exact semi-implicit step, convergence/epsilon stop, retarget, invalid config, determinism |
| `spring_runtime` | sample declarations, layout/paint dirty, settle/finish, retarget final, callbacks, dt guards |
| `animation_overlay` | target filtering, later-sample precedence, property merge, unanimated preservation |
| `transition` | shorthand lists, time units, bezier/steps commas, defaults, invalid specs |
| `transition_longhand` | property/duration/delay/easing lists, cycling, defaults, negative delay, invalid slots |
| `transition_runtime` | exact-vs-all match, 0→1 sample, fill-final, zero duration, style diff, units/colors, invalid guards |
| `transition_lifecycle` | supersede same target/property, preserve other keys, current-value restart, callback suppression |
| `transition_pipeline` | longhand parse → style diff → tick → overlay, dirty/wake, untouched properties, settled style |
| `batched2d` | batching/vertex counts across texture/scissor changes |
| `batched2d_vulkan_smoke` | Vulkan 1.3 dynamic rendering smoke |
| `batched2d_vulkan_validation` | Vulkan render with validation layers |
| `codegen_cli` | CLI regeneration, `--check` drift of the generated base, developer files never rewritten |

Run:

```bash
ctest --preset dev
ctest --preset ci
```

## 4. Golden tests

- Fixed offscreen size, DPI/scale, fonts, clock, and inputs.
- Bit-exact comparison on the software path; reviewed `--update-goldens` only.
- GPU runs are smoke tests with tolerance; they never update baselines.
- Each failure emits an image diff + `report.json` with structural data.
- See [`golden-tests-v1.md`](../specs/golden-tests-v1.md).

## 5. Deterministic mode

- Simulated monotonic clock and fixed timestep.
- Input/OS event scripts (resize, DPI, fold, power, IME).
- Fixed locale/time zone/ICU data.
- Committed fonts and assets; no system lookups.
- Single-threaded/deterministic executor; no detached tasks.
- No network; filesystem access restricted to fixtures.

## 6. Platform tests

- Windows: Win32 message loop, DPI, resize, power, display topology.
- Linux: X11 and Wayland separately; RandR (X11 display-configuration extension)/wl_output (Wayland display object), configure/ack (Wayland resize handshake), input.
- Android/iOS/macOS: Big Step F (production breadth), no platform tests yet.
- Use synthetic events where possible; device smoke tests for real OS quirks.
- No platform-specific assumptions in unit tests; use a fake HAL.

## 7. Performance and memory

- Frame-time budgets per stage (style/layout/paint/render).
- Allocation counters: steady-state frame allocates zero after warm-up.
- Cache hit/miss/eviction metrics; atlas pages; GPU memory.
- Static UI idles: zero presents/submissions after settling.
- Benchmarks are explicit, opt-in, and not shipped in release.

## 8. Sanitizers and static analysis

- ASan (AddressSanitizer)/UBSan (UndefinedBehaviorSanitizer) on unit/integration tests on toolchains that support them (the supported list is not specified).
- TSan (ThreadSanitizer) for async/threading paths.
- Validation layers for Vulkan debug builds (mandatory).
- clang-tidy/format checks in CI.
- Static link graph check (no unexpected dynamic third-party libs).

## 9. Fuzzing

- CSS tokenizer/parser, JSX/TSX parser adapter, IR validation, bindings manifest.
- Image/asset decoders with size limits.
- IPC message parser (designer).
- Bounded corpora and timeouts; crashes are failures.

## 10. AI-agent feedback

Golden failures produce:

- `report.json`: node ids, bounds, colors, dirty reasons, diff regions
- image diff
- reproduction command + seed/event script

This is the structured feedback channel for automated visual regression fixes.

## 11. CI

CI matrix (`.github/workflows/ci.yml`):

| Job | Toolchain | Coverage |
|---|---|---|
| Linux | GCC + Ninja + Vulkan SDK/lavapipe | format, full build with `TESSERA_WARNINGS_AS_ERRORS=ON`, null tests, Vulkan smoke + validation, static-runtime check, offscreen artifact |
| Windows | MSVC + VS2022 | null/offscreen build with `TESSERA_WARNINGS_AS_ERRORS=ON`, tests |
| macOS | AppleClang | null/offscreen build with `TESSERA_WARNINGS_AS_ERRORS=ON`, tests |

Linux is the full GPU gate (lavapipe is the deterministic software Vulkan driver); Windows/macOS
gate portable compilation and the null/offscreen paths until their Vulkan SDK setup is added.
Real-GPU runs are local/nightly smoke only, never golden baselines.

## 12. Test conventions

- UI/compiler unit tests: `tests/unit/<component>_tests.cpp`, registered in
  `tests/unit/CMakeLists.txt`.
- GPU tests: `tests/gpu/<area>/`, registered in `tests/gpu/CMakeLists.txt`; see
  [`gpu/testing.md`](gpu/testing.md).
- Tests return nonzero on failure and print a clear message.
- The engine uses no test framework: `main()` returning nonzero. App tests use the in-tree runner of
  `tessera/testing/test_case.hpp` (`TESSERA_TEST_CASE`, `--filter`, `--junit`) by default, or plug
  Catch2 or GoogleTest into the failure sink; [`app-testing-tsx.md`](app-testing-tsx.md) records the
  decision (#839).
- Fixtures live in `tests/fixtures/` (GPU: `tests/fixtures/gpu/`); golden baselines in
  `tests/golden/` (GPU: `tests/golden/gpu/`).
- Do not commit generated artifacts or machine-specific paths.

### 12.1 GPU test tree

```text
tests/gpu/{rhi,resources,pipelines,frames,backends,shaders,batched2d}/
tests/integration/gpu/
tests/golden/gpu/
tests/fixtures/gpu/
tests/benchmarks/gpu/
```

New GPU tests go under `tests/gpu`; do not add them to `tests/unit`. The null backend covers
command/validation structure; lavapipe/software covers pixels; real GPUs are smoke/tolerance only.

### 12.2 Light error writer, opt-in telemetry, stream conversion

Including `<iostream>` costs about 0.68 s of CPU per translation unit (gcc 15, `-std=c++23 -O0`);
most test files include it only to print a failure with `std::cerr` (status below). New tests write
`tessera::testing::err() << "FAIL: " << x << "\n";` (`include/tessera/testing/err_stream.hpp`; `out()`
for stdout). The header uses only `<string>`, `<string_view>` and `<cstdio>`, appends to a string and
writes it with one `fwrite` when the statement ends, so the bytes equal the iostream statement's.
Differences from iostream, all deliberate: `bool` prints `1`/`0`, floating point uses `%g` (the
iostream default), pointers print `0x` plus lowercase hex (`0` when null), an enum prints its integer
unless an ADL `tessera_test_name(E)` returning a `string_view` is visible, and there is no `std::endl`
(write `"\n"`) and no manipulators or user `operator<<`: such a statement keeps `<iostream>`. The
header has no library dependency (most tests link nothing); `expect.hpp` uses it too and no longer
includes `<iostream>`/`<sstream>`, keeping `print_value`'s output (`enum(N)` for scoped enums,
`<unprintable>` otherwise).

Measured include cost (gcc 15.2, `-O0`, mean CPU of 10 `-c` runs of a TU with `<string>` and
`<vector>`, box under load): base 0.63 s, plus `<iostream>` 1.73 s, plus `err_stream.hpp` 0.64 s,
plus `<cstdio>` 0.63 s, so the writer costs within noise of `<string>` alone.

Telemetry is opt-in: when `TESSERA_TEST_TELEMETRY` names a file, `expect.hpp`'s `note_case` and every
failure append one JSON line `{"event":"case|failure","case":"name","cases":N,"failures":N,"ms":N,"pid":N}`
(`include/tessera/testing/telemetry.hpp`, `src/testing/telemetry.cpp`, in `tessera_testing`). The line
travels the diagnostics path: a `diagnostics::Logger` forwards a `LogRecord` to a sink and the two
counters live in a `MetricsRegistry`. `ms` is monotonic time since the first record, sampled from
`steady_clock` only on this path; unset, nothing is read, opened or timed and test output is
unchanged. No assertion may read the variable.

`scripts/convert_test_streams.py` (dry-run by default, `--apply` writes, `--sample N` picks a
directory-spread batch) converts a `tests/**/*.cpp` file only when every use of iostream is a
`std::cerr/cout << ...;` statement (`std::endl` becomes `"\n"`, `std::flush` is dropped); files using
`std::hex`, `setw`, `fixed`, `std::ostream`, string/file streams or `std::cin` are listed and left alone.
`scripts/convert_test_streams_skip.txt` lists files the converter must leave alone because converting
them exposed a warning or lint finding in the file itself (one `path | reason` per line, checked by a
test). Build the converted targets with the CI flags (`cmake --preset ci -DTESSERA_WARNINGS_AS_ERRORS=ON`,
gcc -O3) and run clang-tidy with the promoted checks of `scripts/ci/lint_changed.sh` on every changed
file: batch 1 surfaced one gcc maybe-uninitialized error and five `bugprone-unused-return-value` or
`bugprone-suspicious-stringview-data-usage` findings in the touched files, all fixed in the files. A converted file must compile, so build the converted targets before committing. `--sample N
--targets-from build/compile_commands.json` takes whole multi-file CMake targets first, then fills
with a directory spread; it skips files no configured target compiles (they cannot be verified) and
files that keep another stream header. A file that included `<iostream>` without using it just
loses the include; a CRLF file stays CRLF.

Conversion status (hand-written `tests/**/*.cpp`): the pilot converted 80 files, batch 1 another 149
(each verified with a gcc `-Werror` build of its targets, their ctest entries and a clang
`-fsyntax-only` sample). 819 files still include `<iostream>`: 645 are convertible (2 of them keep
`<sstream>`/`<fstream>` and save little) and 174 are not: 77 `std::ifstream`, 38 `std::ofstream`, 33
within 20 lines of the 500-line source limit (the longer call makes clang-format wrap lines, and one
file crossed the limit), 8 `std::ostringstream`, 5 `std::cout` not at the start of a statement, 5
`std::fixed`, 2 `std::istringstream`, 2 `std::ostream`, 1 each of `std::hex`, `std::left`,
`std::setw` and a using-declaration. Measured on batch 1 (gcc 15.2 `-O0`, the target's own flags, CPU user+sys, 5 runs
per file, 6 files): the mean per-TU compile drops from 2.29 s to 1.81 s (0.48 s, 21%); five of the six
files save 0.53 to 0.59 s each, the sixth includes other heavy headers and saves nothing.

Batch 2 (first half of the remaining files by path order, `tests/gpu` through `tests/unit/harfbuzz_*`): 307
files converted. Of the 322 selected, 15 are compiled only on Windows, macOS, with libcurl or by no
CMake target on the Linux verification box, so they could not be built there; they went on the skip list
with that reason instead of being converted unverified (Windows UIA/wincred/shell tests, the Vulkan
swapchain tests, the Metal texture-array test, the loopback net test, the SQL VFS test and one orphan
file). Verification: every converted object compiled with gcc 15 `-O3 -Werror` (the `ci` preset, PCH
on, no compiler cache), clang-format 22.1.3, and the promoted clang-tidy checks on every changed file,
which flagged ten pre-existing findings in seven of the files (three `bugprone-use-after-move` in tests
that assert the moved-from state, now `NOLINTNEXTLINE` with the reason; `(void)` casts of
`[[nodiscard]]` results, which the check still reports, now asserted; one `std::copy_n(text.data(), n, ...)`
on a `string_view`, now iterator based). One target (`canvas_viewport_limit_tests`) had never needed
`include/` on its path and gained it. Measured on a loaded box (gcc 15 `-O3`, the targets' own flags with
the shared PCH, CPU user+sys, minimum of 3 interleaved runs per file, every second converted file, 154
files): 584.7 s before, 526.9 s after, 57.7 s or 9.9% less, a median of 0.53 s per file, about 115 s
for the 307 files. `<iostream>` is not in the shared PCH, so the saving survives it.

Batch 2 was split by path order over the 645 convertible files: part A took the first 320, part B the
last 324 (`tests/unit/harfbuzz_shaper_tests.cpp`, which part A also converts and so is left to it, to
`tests/unit/z_order_tests.cpp`). Part B converted 320 files and
skip-listed 3 (`win32_ime_tests`, `window_wait_tests`, `window_win32_tests`): they are Windows-only, no Linux
target compiles them, so a conversion could not be built or linted there. Part B was verified with a gcc 15
`-O3` `-Werror` ci-preset build of every target (6510 steps, no warning) and the full ctest run (1355 tests: all pass
or skip for lack of a display; `damage_equivalence` aborted once under `-j8` and passed on rerun, it is not a
converted file) and clang-tidy plus pinned clang-format on every changed file.

## 13. Status

- B1: unit + Vulkan smoke.
- B2: style/layout/text/input/loop/dirty/pacing/async/diagnostics tests; first goldens.
- B3: window/swapchain/DPI/lifecycle/OS-event tests; multi-frame sync.
- C: parser/IR/codegen tests; generated-base goldens; generated-code compile tests.
- D: Wasm/IPC/hot-reload/parity tests.

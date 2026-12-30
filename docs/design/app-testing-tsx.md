# App testing: framework adoption, JUnit output, TSX-side tests

Status: design note for #839 and #840, both decided. Implemented: the in-tree runner and the failure
sink (section 2), the JUnit writer (section 2.1) and typed locators (section 3.1). `*.test.tsx` files
will not be built (section 3.2). Context: [`guides/testing-your-app.md`](../guides/testing-your-app.md),
[`testing.md`](testing.md) section 12.

## 1. Problem

Before #839, every test, engine or app, was a `main()` returning `testing::failures()`. One binary was one pass or
one fail: no discovery, no filtering, no per-case reporting, no CI-dashboard output. And app tests were
C++ only, addressing nodes by magic automation id (`1004`).

## 2. Framework adoption (#839)

| | Option | Cost | Fit |
|---|---|---|---|
| A | In-tree runner (`TESSERA_TEST_CASE`, filter, JUnit) | we own ~300 lines | no dependency, deterministic by construction |
| B | Catch2 v3 (BSL-1.0) for app tests | dependency + notices entry | familiar, heavy compile |
| C | GoogleTest (BSD-3) for app tests | dependency + notices entry | most familiar, heaviest |
| D | Adapter: `expect` reports through a sink, apps pick a framework | one adapter per framework | `tessera_testing` stays dependency-free |

Decided (owner, 2026-12-16, #839): **D with A as the default adapter.** The engine keeps its `main()`
style. `tessera_testing` links no backend and no shipping target links a framework (guarded by
`testing_isolated`); Catch2 and GoogleTest are not dependencies of Tessera.

- **One sink.** Every failure is born in `report_failure` (`expect.hpp`), which counts it, records it
  and passes a `Failure{message, where}` to one replaceable function pointer (`set_failure_sink`).
  Counting is not part of the sink, so replacing it cannot turn a failing `main()` or runner green.
- **Runner** (`test_case.hpp`, `src/testing/test_runner.cpp`): `TESSERA_TEST_CASE`, `TESSERA_TEST_MAIN`,
  `--filter`, `--list`, `--junit`. Cases run in (file, line) order. An unknown argument, an empty
  selection, a duplicate name or an unwritable report exits 2, so a mistake never reads as a pass.
- **Other frameworks** install a sink; the framework owns discovery and reporting. The adapter is a
  few lines in the app, documented in [the guide](../guides/testing-your-app.md), not shipped here.

Not provided: fatal assertions (`return` on a false `expect`), per-case process isolation, fixtures
(use a local object) and per-case CTest discovery.

### 2.1 JUnit output

`include/tessera/testing/junit.hpp`: `JunitReport::run_case(name, body)` attributes failures to cases
and `write_if_requested(argc, argv)` writes JUnit XML to `--junit=<path>`. The runner uses it; a
hand-written `main()` can use it alone. Deterministic: no timestamp, host or duration (`time="0"`; ctest
holds durations), so the bytes are stable. The path is an explicit flag, never an environment variable.

## 3. TSX-side tests (#840)

| | Option | Determinism | Preview parity | Cost |
|---|---|---|---|---|
| 1 | `*.test.tsx` DSL lowered to `TestApp` calls | same stack as C++ tests | tests the generated C++ | new compiler surface |
| 2 | JS runner over the Wasm IR evaluator | JS timing in the loop | tests the evaluator, a second implementation | reuses evaluator, new runner |
| 3 | Stay C++, generate typed locators | unchanged | unchanged | small generator change |

Decided: **option 3 covers V1; option 1 will not be built** (owner, 2026-12-30, #840). Option 2 is rejected as the primary path: it would pass
while the shipped C++ is wrong, which is the failure parity gates exist to prevent.

### 3.1 Typed locators (option 3)

For each component with an `automationId` or manifest-named node the generator emits, in the `.g.hpp`,
a namespace `CounterCard_ids` with `inline constexpr std::uint64_t add_button = 1004;`. The ids
already come from the manifest, so this adds no new source of truth; a renamed node is a compile error
in the test. Implemented (#1150): `src/compiler/codegen/src/core/emit_locator_ids.cpp`; the name is the static
accessible name (the manifest rule) plus the kind (`add_button`), else `<kind>_<n>` counted per kind, with a
`_2` suffix on a repeat; looped nodes are skipped. `acceptance_tests.cpp` uses the constants.

### 3.2 `*.test.tsx` (option 1): will not be built

`render`, `tap(byText(..))`, `expectText(..)` would lower to the same `TestApp` calls through IR
(codegen consumes IR only). It would need a test-file entry in the analyzer and a lowering. The owner
decided (2026-12-30) that it will not be built: the typed locators of section 3.1 cover V1.

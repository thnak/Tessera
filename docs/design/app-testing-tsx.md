# App testing: framework adoption, JUnit output, TSX-side tests

Status: design note for #839 and #840. Part 1 (JUnit writer) is implemented; the rest waits for an
owner decision. Context: [`guides/testing-your-app.md`](../guides/testing-your-app.md),
[`testing.md`](testing.md) section 12.

## 1. Problem

Every test, engine or app, is a `main()` returning `testing::failures()`. One binary is one pass or
one fail: no discovery, no filtering, no per-case reporting, no CI-dashboard output. And app tests are
C++ only, addressing nodes by magic automation id (`1004`).

## 2. Framework adoption (#839)

| | Option | Cost | Fit |
|---|---|---|---|
| A | In-tree runner (`TESSERA_TEST_CASE`, filter, JUnit) | we own ~300 lines | no dependency, deterministic by construction |
| B | Catch2 v3 (BSL-1.0) for app tests | dependency + notices entry | familiar, heavy compile |
| C | GoogleTest (BSD-3) for app tests | dependency + notices entry | most familiar, heaviest |
| D | Adapter: `expect` reports through a sink, apps pick a framework | one adapter per framework | `tessera_testing` stays dependency-free |

Recommendation (owner decides): **D with A as the default adapter**. `expect.hpp` already funnels every
failure through one function (`report_failure`), which is the sink an adapter would replace. The engine
keeps its `main()` style. Constraint for all options: `tessera_testing` links no backend and no shipping
target links a framework (guarded by `testing_isolated`).

### 2.1 What is implemented without the decision

`include/tessera/testing/junit.hpp`: `JunitReport::run_case(name, body)` attributes failures to cases
and `write_if_requested(argc, argv)` writes JUnit XML to `--junit=<path>`. It needs no registry and is
valid under A, B-with-adapter and D. Deterministic: no timestamp, host or duration (`time="0"`; ctest
holds durations), so the bytes are stable. The path is an explicit flag, never an environment variable.
Discovery and filtering are left to the decision (they need a registry, hence option A or a framework).

## 3. TSX-side tests (#840)

| | Option | Determinism | Preview parity | Cost |
|---|---|---|---|---|
| 1 | `*.test.tsx` DSL lowered to `TestApp` calls | same stack as C++ tests | tests the generated C++ | new compiler surface |
| 2 | JS runner over the Wasm IR evaluator | JS timing in the loop | tests the evaluator, a second implementation | reuses evaluator, new runner |
| 3 | Stay C++, generate typed locators | unchanged | unchanged | small generator change |

Recommendation: **do 3 now, evaluate 1 later.** Option 2 is rejected as the primary path: it would pass
while the shipped C++ is wrong, which is the failure parity gates exist to prevent.

### 3.1 Typed locators (option 3)

For each component with an `automationId` or manifest-named node the generator emits, in the `.g.hpp`,
a namespace `CounterCard_ids` with `inline constexpr std::uint64_t add_button = 1004;`. The ids
already come from the manifest, so this adds no new source of truth; a renamed node is a compile error
in the test. Implemented (#1150): `src/compiler/codegen/src/core/emit_locator_ids.cpp`; the name is the static
accessible name (the manifest rule) plus the kind (`add_button`), else `<kind>_<n>` counted per kind, with a
`_2` suffix on a repeat; looped nodes are skipped. `acceptance_tests.cpp` uses the constants.

### 3.2 `*.test.tsx` (option 1)

`render`, `tap(byText(..))`, `expectText(..)` would lower to the same `TestApp` calls through IR
(codegen consumes IR only). It needs a test-file entry in the analyzer, a lowering, and an ADR if it
changes the compiler's input contract. Not started; revisit after 3.1 shows what authors still miss.

## 4. Follow-ups

- Owner decision on section 2 (A/B/C/D).

# ADR-127: Tessera safety profile

- Status: Proposed
- Date: 2026-12-10
- Area: governance
- Issues: #1487, #1508, #1513, #1520, #1560
- Evidence: Proposed safety profile; [check_nodiscard.py](../scripts/check_nodiscard.py), the warning gates and the nightly sanitizer lane implement the currently enforced rules, the profile itself awaits acceptance.
- Related: [ADR-015](ADR-015-code-style-build-cache.md), [ADR-022](ADR-022-diagnostics-and-profiling.md),
  [ADR-038](ADR-038-cpp23-baseline.md), [ADR-070](ADR-070-frame-arena-not-pmr.md),
  [ADR-122](ADR-122-generative-ui-sandbox.md), [code-style.md](../docs/guides/code-style.md),
  [security.md](../docs/design/security.md), issues #1487, #1508 to #1513, #1520, #1560

## Context

NASA/JPL's "Power of Ten" (Holzmann, 2006) is ten rules for code that must not fail: restrict control flow to simple
constructs and ban recursion (1), give every loop a fixed upper bound (2), allocate nothing after start-up (3), keep functions
short, about one printed page (4), use at least two assertions per function (5), declare data at the smallest scope (6),
check every return value and every parameter (7), limit the preprocessor (8), restrict pointers to one level of
dereference (9), and compile with all warnings on, at the strictest setting, with zero warnings and daily static
analysis (10).

Tessera is a UI framework, not a flight computer, but one part of the profile is exactly its threat model. The
generative-UI work ([ADR-122](ADR-122-generative-ui-sandbox.md)) feeds model-written TSX and IR into the compiler and
the engine, and the engine already reads untrusted SVG, CSS imports, selectors and manifests. A recursion or a loop on
those paths with no explicit cap turns hostile or merely generated input into a stack overflow or a hang. The audit
rounds of November and December found eight such defects, all the same shape:

| Issue | Path | Unbounded thing |
|---|---|---|
| #1510 | selector matching | one recursion per compound of a complex selector |
| #1520 | codegen `finish_one` | one recursion per import-chain link |
| #1487 | scene style tree, `~Node` | one recursion per scene level |
| #1511 | SVG decode | ThorVG recursed per nesting level before `max_depth` applied |
| #1512 | `drop-shadow()` | float to int32 cast of an unbounded offset |
| #1513 | `GpuPathDocumentCache` | one entry could exceed `max_bytes` |
| #1508 | form `Field` name | unescaped text emitted into a C++ literal |
| #1509 | CSS imports | an import escaped the project root |

Main also went red twice on the clang lane alone (an unused `kNaN`, an `offsetof` on a non-standard-layout type, #1560)
because only the nightly sanitizer lane builds with clang `-Werror`; nobody read the nightly failure for a day.

The ten rules were not written for this codebase, and four of them do not fit. This ADR records which are adopted as
written, which only warn, and which are not adopted, so a reviewer and an agent apply the same profile.

## Decision

The profile is the classification below. "Enforced" means a violation fails a gate, a lint run that gates, or a test.

| Rule | Class | In Tessera |
|---|---|---|
| 1 Simple control flow, no recursion | **Enforce** on untrusted paths | Section 1 |
| 2 Every loop has a limit | **Enforce** on untrusted paths | Section 1 |
| 3 No allocation after start-up | **Not adopted** | Section 4 (narrower rule kept) |
| 4 Function size | **Warn only**, ratcheted | Section 3 |
| 5 Two assertions per function | **Not adopted** | Section 5 |
| 6 Smallest scope for data | Enforced (already met) | Section 2 |
| 7 Check every return value | **Enforce**, extended | Section 2 |
| 8 Limited preprocessor | Enforced (already met) | Section 2 |
| 9 Restricted pointers | Enforced (already met) | Section 2 |
| 10 Zero warnings, analysed daily | **Enforce**, fixed | Section 2 |

### 1. Rules 1 and 2: bounded recursion and loops on every untrusted path

An **untrusted path** is any code whose work depends on input the author of the program did not write: TSX and IR from
generative UI or from a project the tool opens, SVG and other assets, CSS and its imports, selectors and `@` rules,
manifests and wire messages, and scene depth. A scene counts because a manifest, a list or a model can build it.

On an untrusted path:

1. **Recursion is bounded by a named cap or replaced by an explicit work list.** A recursive function carries its depth
   as a parameter (or the data structure is bounded before the walk) and stops at a `constexpr` cap named
   `kMax<Thing>Depth`, `kMax<Thing>Compounds`, `kMax<Thing>Steps` or similar, declared next to the type or in the
   module's limits header, never a literal at the check. Where the natural cost is unbounded, the walk is iterative.
2. **Every loop whose count comes from input has a limit** from the same family of constants: a cap on iterations,
   passes, rounds, items, bytes or closure size.
3. **Exceeding a cap yields a value, not a crash**: a named error code or a diagnostic with a stable id, so the cause is
   visible to the author and to the model that wrote the input. A cap that silently truncates is not enough.
4. **The cap is enforced where the data enters, and again where a different producer could bypass it.** The parser
   caps a selector, and `matches()` re-checks, because a blob reader can build a selector without the parser (#1510).
   Third-party code that recurses is guarded before the bytes reach it (the SVG prescan counts nesting before ThorVG
   runs, #1511).
5. **A test feeds pathologically deep or long input**, deeper than the cap by a factor that would overflow a default
   8 MiB stack if the cap were removed, and asserts the named error (or, for an iterative walk, that nothing crashes
   and every item is visited once). A cap without such a test is not accepted in review.

Current caps, as evidence that the pattern is the tree's habit and not new: `kMaxNestedSelectorDepth` 16,
`kMaxSelectorCompounds` 64, `kMaxAtRuleDepth` 32, `kMaxSnapshotDepth` 64, `kMaxStyleTreeDepth` 512,
`kMaxImportChainDepth` 256, `SvgLimits::max_depth` 32 with the prescan nesting check, `kMaxIrDepth` 128 and
`kMaxJsonDepth` 64. Sixty-one files declare a `kMax*Depth`. The hardening that ships with this ADR closes the last
unbounded walk the audit found: `ChildList` teardown (the recursion behind `~Node`, #1487) hands children to a
per-thread work list past 64 nested levels, so destroying a scene is O(1) stack for any depth.

Outside untrusted paths, recursion and unbounded loops stay legitimate (a layout pass over a tree the program itself
built, a tessellator, the event loop). The profile does not ban them; it requires that code which can be reached from
untrusted input names its bound.

**How it is checked:** the unit tests listed in Consequences (one regression per cap), the nightly fuzz lane
([fuzz.yml](../.github/workflows/fuzz.yml)) for parsers, and the review rule above. `misc-no-recursion` is the lint
that finds the recursive functions; it is not promoted to a gate. Measured over `src/compiler`, `src/ui/style`,
`src/ui/scene`, `src/rendering/path` and `tools/codegen` (clang-tidy 21), it reports 373 functions inside a recursive
call chain (about 330 in the compiler, 54 in style, 29 in scene), nearly all recursive-descent parsers and tree walks
that are bounded by a cap; a gate would need a suppression naming the cap on each. The follow-up below is to audit that
every one of them has one. A reviewer runs it on a changed untrusted-path file
and expects every hit to name its cap.

### 2. Rules 6, 7, 8, 9, 10: enforced, with the evidence they already hold

- **Rule 7, check every return value.** Recoverable failures are `std::expected` ([ADR-038](ADR-038-cpp23-baseline.md)),
  and `-Werror` turns an ignored `[[nodiscard]]` result into a build error. Of 178 `std::expected`-returning declarations
  in the public headers, 169 were marked; of the nine that were not, eight (`ServiceContext::provide/freeze`,
  `ServiceRunner::add/prepare`, `Transaction::execute/query` in `sql.hpp`, `TestApp::provide/prepare`) are marked now and
  one (`await_resume`, whose result a `co_await` always consumes) is exempt. The new gate
  `scripts/check_nodiscard.py` (in `scripts/gates.py`) fails when a public declaration returning `std::expected` is not
  `[[nodiscard]]`, so the count stays at zero. `bugprone-unused-return-value` is already promoted in
  `scripts/ci/lint_changed.sh`. Status enums and `bool` results are marked by convention and review, not by a gate;
  a heuristic over `bool` would flag every predicate.
- **Rule 10, zero warnings, analysed daily.** `TESSERA_WARNINGS_AS_ERRORS` is ON by default, gcc and MSVC (`/WX`) gate
  every push, and the nightly sanitizer lane builds with clang `-Werror`, so it is the daily clang analysis. #1560 was
  that lane failing on two clang-only warnings in unchanged code; both are fixed (a dead constant, and an
  `offsetof` pin that the size pin already implies). The rule from now on: **a red nightly sanitizer or fuzz issue is
  a broken main** and the next landing fixes it before new work; a sanitizer finding in Tessera's own code is fixed,
  never suppressed (only third-party libraries are listed in `tests/sanitizers/*.supp`). No new CI lane is added: CI is
  scarce, and clang on the PR lanes would double the compile cost to catch what the nightly lane already reports.
- **Rule 6, smallest scope.** File-local helpers live in anonymous namespaces, members are private with a `_` suffix,
  there is one primary type per header ([code-style.md](../docs/guides/code-style.md)), and mutable globals are rare
  and named (`g_*` counters in the scene). It is enforced by review and by `clang-tidy` naming checks, not by a
  dedicated gate, and no `-Wshadow` is enabled today.
- **Rule 8, limited preprocessor.** Macros are `TESSERA_UPPER_SNAKE` and rare (93 `#define` lines in `src` and
  `include` together; headers use `#pragma once`); templates, `constexpr` and
  `if constexpr` do the rest. Enforced by review and the identifier-naming check.
- **Rule 9, restricted pointers.** `unique_ptr` owns, `shared_ptr` only for genuinely shared lifetime, a raw pointer is a
  non-owning observer, and spans and string views carry a length. The rule as Holzmann wrote it (one level of
  dereference, no function pointers) is not adopted literally: Yoga and Vulkan callbacks need function pointers, and
  the RHI is C-shaped at its edge.

### 3. Rule 4: function size warns, then ratchets

`readability-function-size` is enabled in `.clang-tidy` with `LineThreshold: 100`. It is a warning for new and changed
code: `scripts/ci/lint_changed.sh` lints only the translation units a change touches and does not promote the check,
so it prints on the files a change touches and never fails the job.

The threshold comes from the repository, not from the original "60 lines". Measured with `lizard` 1.26.1 over `src`,
`tools` and `include` (17 629 functions; length is end line minus start line plus one, blank lines and comments
included, like the lint's count):

| Length | Functions over it | Share |
|---|---|---|
| p50 / p90 / p99 / max | 8 / 35 / 107 / 449 | |
| 60 lines | 685 | 3.9% |
| 80 lines | 361 | 2.0% |
| 100 lines | 207 | 1.2% |
| 150 lines | 70 | 0.4% |
| 200 lines | 38 | 0.2% |

The p99 is 107, so 100 is the first number that flags about one function in a hundred, which a reviewer can act on.
Sixty would flag 685 existing functions and make the warning noise.

**Ratchet.** The threshold drops one step (100, then 80, then 60) in the pull request that brings the count of
functions over the *next* step below 1.0% of all functions (today 2.0% for 80 and 3.9% for 60), measured with the
recipe above (`pip install lizard==1.26.1`, then `lizard --csv -l cpp src tools include`). A drop is never
reverted, and the PR that drops it records the new counts here. Splitting a function to satisfy the warning must cut
along a responsibility; a split that only moves lines between two helpers with a shared mutable state is worse than a
long function and is rejected in review.

### 4. Rule 3 is not adopted; a narrower rule stays

"No allocation after start-up" assumes a fixed workload. Tessera builds scenes, layouts and style tables at run time
from a program the framework has not seen, so a ban would forbid the product. What stays, and is already
enforced:

- **No hidden allocation on a frame or hot path** (AGENTS.md non-negotiables, [ADR-070](ADR-070-frame-arena-not-pmr.md)
  frame arena), checked by the allocation budget (`scripts/check_alloc_budget.py`) and the memory-budget gate over
  hot-type sizes and allocation counts.
- **Bytes are accounted**: the per-node byte ledger ([node-footprint.md](../docs/design/node-footprint.md)) and the
  64-byte group rule ([node-cache-line-groups.md](../docs/design/node-cache-line-groups.md)).
- **A cache that grows has a byte bound** (`GpuPathDocumentCache` `max_bytes`, now enforced for a single oversized
  entry, #1513).

### 5. Rule 5 is not adopted

Two assertions per function produces noise and dead checks in a codebase of 17 000 functions, most under ten lines, and
assertions that are compiled out in Release verify nothing in the shipped binary. What stays: `static_assert` pins
for sizes, layouts and enum contracts (the cache-line and memory-budget gates), real invariant checks that report an
error value, and tests. An assertion is added where it states an invariant a reader needs, never to meet a count.

## Consequences

- Reviews of untrusted-path code get a checklist: cap named, error named, bypass covered, pathological test present.
  The same checklist is how generated code from [ADR-122](ADR-122-generative-ui-sandbox.md) is held to the engine's limits.
- Each enforced rule has a check: rules 1 and 2 by the regression tests below and the fuzz lane; rule 7 by
  `check_nodiscard.py` and `bugprone-unused-return-value`; rule 10 by `-Werror` on every lane and the nightly clang
  lane; rule 4 by the advisory `readability-function-size` and the ratchet; rules 6, 8 and 9 by review and naming
  checks, which is the weakest enforcement in the profile and is said so.
- Regression tests added or confirmed for the eight audit defects: selector compounds
  (`selector_tests`, `selector_match_tests`), codegen import chain and CSS import containment
  (`codegen_import_safety_tests`), style-tree depth (`scene_style_metadata_tests`), `ChildList` teardown at 400 000
  levels (`scene_deep_teardown_tests`), SVG nesting (`svg_loader_tests`), `drop-shadow` offsets
  (`filter_value_tests`), the oversized document (`gpu_path_encoder_tests`) and form-name escaping
  (`forms_form_codegen_tests`).
- The `[[nodiscard]]` gate can only be satisfied by adding the attribute, so a caller that ignored an error now fails
  to compile. The eight newly marked APIs had no ignoring callers in the tree.
- The function-size warning adds output to changed files; it does not fail a PR, so it costs review attention, not CI.

## Alternatives considered

- **Adopt all ten rules literally.** Rejected: rules 3 and 5 conflict with a run-time scene builder and a 17 000-function
  codebase, and a 60-line limit flags 685 existing functions.
- **A hard function-size gate.** Rejected for now: no baseline file can express "changed code only" the way
  `check_source_size.py` does for files, and a gate on 207 existing offenders would need an allowlist longer than the
  rule is worth. The ratchet reaches the same end without it.
- **Ban recursion outright.** Rejected: layout and style passes over a program-built tree are clearer and cheap as
  recursion; the risk is only where input controls the depth.
- **Run clang on every PR lane.** Rejected for CI cost; the nightly lane plus the "red nightly is a broken main" rule
  gets the same coverage at one day of latency.
- **`misc-no-recursion` as a gate.** Rejected for noise (see section 1); kept as a review tool.

## Follow-up

- Audit the 373 recursive functions above and the loops that take a count from input: each must name its cap, and
  one that does not becomes an issue with a pathological-input test. This ADR does not claim the sweep is complete,
  only that the eight known defects are closed.
- Drop the function-size threshold when the ratchet allows; record the counts in section 3.
- After the owner accepts this ADR, change Status to Accepted and add the rule list to `docs/guides/code-style.md`.

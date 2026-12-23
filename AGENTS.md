# AGENTS.md — Tessera

Working name. This file is the operating manual for any coding agent (and for humans)
working in this repo. Read it before touching code. Contribution workflow:
[`CONTRIBUTING.md`](CONTRIBUTING.md).

## What this project is

A cross-platform C++ UI framework:

- **DSL**: standard React/JSX syntax (`useState`, `useEffect`, `useRef`, `useAnimatedValue`).
- **Production**: a two-tier compiler turns JSX → IR → **native C++** source.
- **Design time**: the same C++ engine compiled to **WebAssembly + WebGPU** for instant,
  emulator-free preview in a browser.
- **Web target (secondary)**: the same app, generated C++ plus developer C++, built with
  Emscripten to run in a browser for demos and trials
  ([ADR-046](decisions/ADR-046-web-target-for-demos.md)); native stays primary.
- **Native backend**: **Vulkan 1.3 is the primary renderer**. WebGPU/Dawn is the browser backend.
- **Core model**: game-engine-style fixed timestep, zero-allocation buffers, retained/immediate
  hybrid, dirty-flag invalidation.
- **Interpreted tier (opt-in)**: the same TSX front end and IR, run by the C++ IR evaluator in the
  running app for UI that does not exist at build time (generative UI, server widgets, plugins, dev
  hot reload), with no JavaScript engine; C++ remains the runtime of both tiers
  (ADR-140 (PR #1803)).
- **AI-friendly**: deterministic offscreen framebuffer + golden-image diff, usable by agents.

## Non-negotiables

1. **Vulkan 1.3 native, WebGPU for WebAssembly.** Never attempt to run Vulkan inside Wasm.
   Two backends, one thin RHI, one shared golden-test corpus.
2. **Buy before build.** Do not re-implement solved infrastructure:
   - Layout: the native formatting-context engine. Grid: the built-in subset or taffy.
   - Vector paths: **ThorVG** or **Skia Graphite** (Vulkan). Never write a path rasterizer in V1.
   - Text: **FreeType + HarfBuzz + SheenBidi + ICU**.
   - GPU memory: **VMA**. Loader: **volk** / `vk-bootstrap`.
   - Browser GPU: **Dawn** (WebGPU).
   The canonical list, with license and module ownership, is
   [`docs/specs/dependencies.md`](docs/specs/dependencies.md). Add every new dependency there.
3. **Thin RHI.** `src/rendering/rhi/` is the only seam between UI/rendering and a GPU API.
   Backends live under `src/rendering/backend/{vulkan,webgpu,null}`.
4. **Compiler is IR-first.** JSX/TSX → `src/compiler/ir` → C++ codegen. Never make codegen
   read the raw parser AST directly.
5. **Generated code and developer code have separate owners** ([ADR-040](decisions/ADR-040-generated-base-and-developer-class.md)).
   Codegen emits a `gen::<Component>Base<Self>` that is never edited or merged; developer C++
   lives in a developer-owned derived class scaffolded once, and a missing `bind::` member is a
   compile error. This is the only codegen path: the legacy struct output, its
   `[DEVELOPER_LOGIC_START/END]` regions, the merger and `EmitMode` are deleted (#209, #210, #218,
   #219), so `generate()` has no mode and the CLI has no `--mode`. The legacy emitters survive only
   as the text source `emit_base.cpp` reshapes into the base.
6. **Deterministic headless tests use a software path.** Golden images come from
   Mesa **lavapipe** or the CPU rasterizer, never from a real GPU framebuffer.
7. **No React runtime in production.** Production is pure C++. React semantics exist only
   at design time (live view in the Wasm viewer, ADR-036) and in the opt-in interpreted tier, which
   is C++ evaluating Tessera IR, not a React or JavaScript runtime
   (ADR-140 (PR #1803)). The model is React-like, not
   React-identical; the compiled UI is "UI-like" and parity with React + browser is a goal,
   not a guarantee.
8. **V1 scope discipline.** The compiled tier supports an explicit TSX subset and rejects
   everything else loudly; the interpreted tier accepts the superset of ADR-140, and a dynamic
   feature in the compiled tier is a `TESSERA_TIER_DYNAMIC_*` diagnostic, never a silent difference.
   Grow the surface through decided ADRs, not ad hoc.
9. **Static linking is a hard requirement** (ADR-012). Tessera and third-party C/C++ libraries
   are linked statically into the app. System components (Vulkan loader/ICDs, OS frameworks)
   stay dynamic. No LGPL/GPL in statically linked code.
10. **Project license is MIT** (ADR-013). Keep shipped dependencies permissive; preserve
    third-party notices. Every new dependency needs an entry in
    [`docs/specs/dependencies.md`](docs/specs/dependencies.md) and
    [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
11. **Power-aware by default** (ADR-019). This is an application framework, not a benchmark.
    Static UI must idle (no presents/GPU work), the loop must never busy-wait, and adaptive/
    on-demand defaults are required. Full-GPU utilization is not a goal.
12. **Never block the UI thread** (ADR-021). Use async/await plus bounded state machines; no
    `vkWaitForFences`/`vkDeviceWaitIdle`, blocking I/O, or indefinite acquire/present on the UI
    thread. No detached tasks. Waiting between ticks on the platform event/timer wait (bounded by
    the next deadline and woken by input, posted completions, or a frame request) is allowed; it
    is idling, not blocking in the sense of this rule.
13. **OS compliance lives in the HAL/runtime** (ADR-020). Styles/animations/components see
    `WindowMetrics`, never window handles, OS messages, or swapchains. Resize/DPI/lifecycle are
    normalized and tested per platform.
14. **Diagnostics are structured, bounded, and optional** (ADR-022). No printf-only debugging;
    logs/traces/metrics/crash/capture are privacy-safe and cheap when disabled.
15. **Native-first boundaries; no production bridges** (ADR-024). The UI/render/input/memory
    hot path is direct C++. No JS/React/scripting runtime, virtual DOM, per-frame FFI/IPC, or
    UI objects across JNI/ObjC/Wasm. The one exception is the opt-in TSX interpreted tier (ADR-140,
    amending ADR-024 items 1-2): an IR evaluator in C++, linked only by apps that use it. Bridges are
    only at OS/build-time/design-time edges; see
    [`docs/design/bridges.md`](docs/design/bridges.md) and
    [`docs/specs/memory-model-v1.md`](docs/specs/memory-model-v1.md).
16. **Error boundaries are the catch point** (ADR-025). Catch synchronous exceptions from
    generated component code at a boundary; async errors are values routed to the owning
    boundary; never throw across threads/FFI. No silent catch; fatal/OOM/cancellation/platform
    errors go to the root handler. See
    [`docs/specs/error-boundaries-v1.md`](docs/specs/error-boundaries-v1.md).
17. **Safety profile** ([ADR-127](decisions/ADR-127-safety-profile.md), proposed). Recursion and
    loops on any path that touches untrusted input (TSX/IR, SVG, CSS and imports, selectors,
    manifests, scene depth) carry a named cap, a named error and a test with pathological input;
    public functions returning `std::expected` are `[[nodiscard]]` (`scripts/check_nodiscard.py`);
    a red nightly sanitizer lane is a broken main. Function size is an advisory warning above
    100 lines; the "no allocation after start-up" and "two assertions per function" rules are not
    adopted.

## V1 platform scope and CI policy

Owner decision of 2026-11-13:

- **V1 targets Windows and Linux.** macOS, Android and iOS, and what only they need (the Metal
  backend, fold and posture backends on Android, mobile integration, native touch shells), are not
  V1. They stay open for the release after V1 and are not planned in this file.
- **Gating lanes:** a change is done when it builds and `ctest` passes on Windows (local) and on
  Linux (local or the Linux CI lane), and the Windows, Linux and WebGPU/Wasm CI lanes are green
  (WebGPU is Tier 1, ADR-049). Issue farming notes that say "all six CI lanes" mean these three
  gating lanes.
- **Advisory lanes:** the macOS, Android and iOS CI lanes (and any other lane added later) are nice
  to have and run nightly and on demand, not on every push. A red advisory lane is noted in the PR
  or issue but never blocks a merge or the next slice, and is not fixed ahead of V1 work unless the
  fix is trivial. Do not add platform-specific code only to keep an advisory lane green.
- **Docs-only changes** (`docs/**`, `decisions/**`, any `*.md`) skip the build lanes and run only the
  light `Docs` workflow, which runs every repository gate (`scripts/gates.py`) without a compiler.
- **Library:** component library stages 0 and 1 ship in V1
  ([ADR-032](decisions/ADR-032-bundled-component-library.md)); stages 2 to 6 follow V1.

## Implementation priority

Owner direction of 2026-12-15: **implementation comes first.** The design for most of V1 is
written; the farm's job now is to turn accepted ADRs and specs into code on `main`.

1. **Milestone order stays.** Work the lowest-numbered open milestone first (M1, M2, ... M8), as
   the [farming protocol](#farming-protocol) says.
2. **Priority tracks go first inside their milestone.** Before any other `ready` item of the same
   milestone, take:
   - **V1-M1, CSS:** typed style values for every longhand
     ([#1807](https://github.com/thnak/Tessera/issues/1807), ADR-085 slices 2-7, a regression check
     instead of a gate), `@import` inlined at build time
     ([#1804](https://github.com/thnak/Tessera/issues/1804)), attached stylesheets
     ([#1805](https://github.com/thnak/Tessera/issues/1805)) and the isolation boundary
     ([#1806](https://github.com/thnak/Tessera/issues/1806)), all per
     [ADR-141](decisions/ADR-141-css-import-scoped-sheets-isolation.md).
   - **V1-M2, element transitions:** `AnimatePresence`
     ([#1808](https://github.com/thnak/Tessera/issues/1808)), `layout-animation`
     ([#1809](https://github.com/thnak/Tessera/issues/1809)), the view-transition compositor
     ([#1810](https://github.com/thnak/Tessera/issues/1810)) and `SharedElement`
     ([#1811](https://github.com/thnak/Tessera/issues/1811)), per
     ADR-139 (PR #1795).
3. **Structural refactors (owner direction 2026-12-16), in this order:** the platform layer
   ([#1853](https://github.com/thnak/Tessera/issues/1853)), then the frame graph
   ([#1854](https://github.com/thnak/Tessera/issues/1854)), then the layout formatting-context layer
   ([#1851](https://github.com/thnak/Tessera/issues/1851)). Tracking: [#1840](https://github.com/thnak/Tessera/issues/1840).
   - The owner decisions are recorded in each issue; its first PR writes the ADR, and the
     implementation starts when that ADR is on `main`. Each refactor replaces its subsystem
     wholesale behind a parity gate (byte-identical goldens, idle tests unchanged, benchmarks not
     slower); no old and new path in parallel on `main`.
   - At most two of them in flight at once, and then only #1851 beside one of the other two:
     #1853 and #1854 both rework the window driver and the frame pipeline.
   - **Freeze the old paths** while a refactor is in flight: no new features on the
     `hal::Window` loop/display seams (#1853), on the hand-written frame paths in
     `prepare_paint_target` (#1854), or on the formatting-context grid/table glue (#1851). Work that needs
     them targets the new layer or waits. The dependent issues say which refactor they wait for.
   - Not blocked by the order: the render-thread spike
     ([#1855](https://github.com/thnak/Tessera/issues/1855)) and steps 1-3 of the decisions cleanup
     ([#1856](https://github.com/thnak/Tessera/issues/1856)); its step 4 (consolidated V1 ADRs)
     waits until the three refactor ADRs are on `main`.
4. **Foundation gaps (owner, 2026-12-17), after the tracks above in their milestone:**
   - **V1-M2, TSX subset foundations:** ISO C++ numeric types and the type table for `%` and
     arithmetic ([#1887](https://github.com/thnak/Tessera/issues/1887)) first, then the Instrument
     mock front-end gaps ([#1884](https://github.com/thnak/Tessera/issues/1884); tracker
     [#1885](https://github.com/thnak/Tessera/issues/1885)). Both touch the IR and the front end, so
     land them one at a time, #1887 before any other front-end issue that changes the IR.
   - **V1-M1, style and capture gaps:** `var()` in shorthands
     ([#1880](https://github.com/thnak/Tessera/issues/1880)), `calc()` in gradient stops
     ([#1881](https://github.com/thnak/Tessera/issues/1881)), per-side border shorthands
     ([#1882](https://github.com/thnak/Tessera/issues/1882)), the remaining Instrument properties
     ([#1883](https://github.com/thnak/Tessera/issues/1883)), alongside typed values (#1807), and
     `capture_frame` keyframe advance ([#1744](https://github.com/thnak/Tessera/issues/1744)), which the
     animation goldens depend on.
5. **Accepted on 2026-12-15; items open once their ADR is on `main`:** ADR-138 media engine
   (#1787-#1791, #1793; milestones M5 and M5b), ADR-139 element transitions, ADR-140 TSX
   interpreter tier (#1796-#1802, M4), ADR-141 CSS (#1804-#1807). Each issue names the PR that
   carries its ADR as "Depends on #n"; the promotion sweep labels it `ready` when that PR has merged.
6. **Code over documents.** A landing is behavior plus tests plus the doc lines that describe it.
   Do not open design-only or docs-only work unless an issue asks for it; when a doc is wrong, fix
   it in the landing that touches that code. Write an ADR only for a decision the owner has to make;
   when an implementation finds a spec gap, take the conservative reading, record it in the PR and
   keep going (see Ambiguity below) instead of stopping to write a proposal.
7. **Spikes and measurements** are still allowed where an ADR asks for evidence, but they serve an
   implementation item; they never replace one.

## Execution loop (default operating mode)

Work as a continuous implementation loop, not a stop-and-wait assistant. A clone can ship the
same idea in parallel; velocity with a green `main` is the advantage.

1. **One Big Goal per cycle.** Pick the next unblocked item from
   [Big Steps](#big-steps-group-work-dont-micro-step) per the [farming protocol](#farming-protocol).
   Write the acceptance in one sentence.
2. **Split the part into independently testable slices.** A slice is one behavior, its tests, and
   its docs. Slices organize the work and the local commits; they are not the unit that lands (see
   [Landing size and CI load](#landing-size-and-ci-load)). Do not bundle unrelated cleanup.
3. **Implement -> test -> format -> commit locally.** Run the format check on changed files, build
   with `TESSERA_WARNINGS_AS_ERRORS=ON`, and `ctest`. Commit locally when green.
4. **Commit locally as often as useful, push once per landing.** Land model -> algorithm ->
   integration -> tests/docs as separate local commits if that helps review, but push only when the
   whole landing is done and verified. Never end a cycle with uncommitted green work.
5. **Continue automatically.** After a commit, take the next slice from the plan; do not stop to
   ask "what next". Report the batch at a natural boundary.
6. **Stop only for:** a destructive/irreversible action, a genuinely ambiguous product decision,
   an external CI failure that needs credentials, or context exhaustion. On context exhaustion,
   commit the current green slice and write the exact next slice in Current focus.

A commit is a checkpoint, not a finish line, and a push is not a checkpoint: it starts CI. Keep
the tree buildable at every commit.

### Farming protocol

How unattended agents pick and land work. Milestones live on GitHub only (no other tracker).

- **Pick:** the priority-track items of the lowest-numbered open milestone first
  ([Implementation priority](#implementation-priority)), then the first unchecked item of that
  milestone's file in [`docs/roadmap/`](docs/roadmap/README.md), skipping items blocked by an open
  ADR PR or already claimed by an open PR (`gh pr list --search "<item words>"`).
- **Blocked by ADR:** ADR-049 and ADR-050 are Accepted (2026-11-12), so their items are open. If an
  item depends on a Proposed ADR, wait until it is Accepted on `main`.
- **Proposed on purpose (owner direction).** An ADR may stay Proposed while its items land, when the
  owner says the decision is expected to move during V1 and locking it would be premature. The owner
  records that direction in the ADR's status line, naming the date and the reason; the items then
  carry `ready` and land normally. This is not a general licence to skip Acceptance: it applies only
  to an ADR whose status line says so, and the ADR is still amended by evidence as its items land.
  ADR-066 is the first such case (owner direction 2026-11-22: the React core set may change as V1
  ports real code, so it stays Proposed and its steps #651 to #654 are open).
- **Spikes:** an item labeled `spike` may depend on a Proposed ADR. It proves one decision with
  measured evidence: it lands off by default (an experimental flag or CMake option) and changes no
  default behavior, its PR appends the requested evidence and what the ADR got wrong to the ADR's
  "Evidence required before Accepted" section, and it never changes the ADR's status. Only the owner
  moves an ADR to Accepted; the items that implement it wait for that, then the sweep below labels
  them `ready`.
- **One landing per PR**, branched from `origin/main`: a whole issue, a whole family or step of a
  multi-part issue, or several related issues together (`Closes #a, #b`). Attach the milestone
  (`gh pr create --milestone "V1-M1 Core runtime"`) and tick each item's checkbox in its
  `docs/roadmap/` file in
  the same PR (`[x]` plus the evidence path). Size rules are in the next subsection.
- **Close or split, never leave open:** the PR body names every issue it finishes as `Closes #n`
  (one per issue, so GitHub closes each on merge). Write it as plain text: `Closes **#199**` or
  `Closes [#199](...)` is not parsed and the issue stays open (#371 did this). An issue the PR only partly finishes is not
  closed and not left as is: either narrow its body to the remaining work in the same PR's
  description and comment on the issue, or open a follow-up issue for the remainder, then close the
  original. A merged PR whose issue stays open with its original text makes the next agent redo it.
- **Format:** check only changed files
  (`git diff --name-only origin/main -- '*.cpp' '*.hpp' | xargs clang-format --dry-run -Werror`);
  do not run the whole-repo format script.
- **Green:** a local Windows build with warnings as errors plus `ctest` is enough to proceed; never
  push to `main` directly and never merge without green tests.
- **Ambiguity:** write the question into the PR description and keep going with the most
  conservative reading; stop only for destructive or irreversible actions.
- **Issue labels** (each roadmap item has a GitHub issue in its milestone):
  `ready` = startable now, `in-progress` = claimed by an open PR or agent, `blocked` = the farm
  could not proceed and the owner must decide or fix something. An issue with none of the three
  waits on an earlier item named in its body; flip it to `ready` when the PR that unblocks it
  merges. Pick `ready` issues in milestone order and swap the label to `in-progress` when you start.
- **Promote unblocked issues:** nothing else flips waiting issues to `ready`, so the agent whose PR
  merges does it, and an agent that finds no `ready` issue runs the same sweep before stopping.
  List open issues with none of the three labels
  (`gh issue list --state open --json number,labels,body`), read the "Depends on", "After", "Waits
  on" and "Needs" lines in each body, and add `ready` only when every named issue is closed
  (`gh issue view <n> --json state`) or the line says the work can start now. Leave an issue
  unlabeled when it is a question or owner decision, needs a measurement first, targets an advisory
  platform lane, changes CI workflows (verifiable only by pushing), or has a dependency you cannot
  confirm; if unsure, comment on the issue instead of labeling it.
- **Marking a task blocked:** when an item cannot be finished (a missing decision, a spec gap, a
  failing dependency, a platform you cannot test), do not guess and do not leave it half done.
  Comment on the issue with the exact blocker, what you tried, and the smallest question or fix
  that would unblock it; swap `in-progress` or `ready` for `blocked`; keep any green partial work
  as a PR only if it stands alone; then take the next `ready` item. The owner clears `blocked`
  after answering.


### Landing size and CI load

CI is the scarce resource: every push starts the gating lanes, and many small pushes queue behind
each other and starve the farm. Agents therefore land big, complete, pre-verified batches.

- **Land a complete body of work.** A PR is a whole issue (or a whole family or step of a
  multi-part issue such as #218), not a slice of one. Do not open a PR that changes only a few
  files or under roughly 300 changed lines unless it completes its issue; when it would, take the
  next `ready` issue in the same milestone or subsystem on the same branch and land them together.
- **Group by area.** When several `ready` issues touch the same files or subsystem (the same
  `CMakeLists.txt`, the same IR or front-end files, one milestone), do them in one branch and one PR.
  Unrelated areas stay in separate PRs so a failure in one does not hold the other.
- **Never push work in progress**, and never push docs-only, format-only, comment-only or
  rename-only changes by themselves: fold them into the next landing. The one exception is a fix for
  a red `main`.
- **Verify before the push, once.** Build with warnings as errors and run the full `ctest` of the
  affected area on Windows (and on Linux when the change is platform-sensitive or cheap to check)
  plus the format check on changed files, so CI runs a single time. Do not push to find out whether
  CI passes, and do not re-push or re-run only to retrigger CI.
- **One landing in flight.** While a PR's CI runs, keep working locally on the next landing in a
  separate branch; push it only after the previous PR has merged (or been fixed after red).
- **Fix red CI in one push.** Collect every failure of one CI run and fix them together; never
  push a fix per failing test.
- **Local commits stay cheap.** A landing may hold many local commits (model, algorithm,
  integration, tests/docs); they cost nothing until pushed. Prefer a squash-merge so `main` keeps
  one commit per landing.

### Subagent lanes

The Lead may fan a cycle out to subagents when the remaining slices are independent. Delegation is
the default for speed, not the exception: the Lead splits, hands off minimal work, and integrates.

- **Lead splits, subagents execute.** The Lead picks the minimal self-contained slice, writes down
  the behavior, the exact files it may touch, a dedicated build directory, and the acceptance
  test, then hands it to one subagent. One writer per file or directory; never two subagents in
  the same files or in the shared index files (`tests/unit/CMakeLists.txt`, root
  `CMakeLists.txt`, `docs/README.md`) unless the Lead pre-registers those lines.
- **Subagents build and test locally** in their own `build/lane-<name>` (warnings as errors,
  focused `ctest` subset, format check on changed files) and report the diff, the tests run, and
  open questions. They do not push, merge, touch `main`, or commit; the shared git index and every
  push stay with the Lead.
- **The Lead owns the gate.** The Lead reviews the diff, re-runs the matching verification at the
  exact HEAD, commits with explicit pathspecs, pushes the branch, opens the PR (naming the
  subagent's contribution), and merges only when the PR is green.
- **Re-slice instead of stretching scope.** A subagent that finds the item larger than agreed
  returns the analysis and stops editing; the Lead splits it again. Subagent output is input to
  the Lead's decision, never a merge on trust.
- Use `subagent` for isolated parallel lanes; use `spawn_teammate` only for a long-lived role that
  needs its own task board row (teammates are append-only and capped). Keep cross-cutting
  refactors, AGENTS.md edits, and shared index files on the Lead.

### Commit batching

One coherent change is one commit: a subsystem slice plus its tests, docs, and index/status
updates belongs together, not in a trail of tiny commits. Do not split a single logical change
just to make diffs smaller, and do not pad a batch to reach a size target. Split only when each
part is independently reviewable or independently revertible. Commits are local; what reaches CI is
a landing (see [Landing size and CI load](#landing-size-and-ci-load)). Before every commit, run the
verification that matches the change (format, build with warnings as errors, `ctest`, and the
relative-link/index checks for docs); a docs-only batch still needs the format and link checks.

### Context compaction

Context compaction is automatic: the harness compacts the session in place at its configured
threshold and the run continues. Do not track a manual context-percentage checkpoint, stop to run
`/compact`, or ask the owner to compact; finish the current coherent batch, keep the tree green,
and continue. Re-read Current focus and the task board after a compaction before picking work.
This is a tooling workflow note, not a Tessera runtime feature or configuration key.

## Big Steps (group work, don't micro-step)

The **V1 milestone is the unit of scheduling**; Big Steps A-F keep their names and sit under the
milestone that finishes them. Milestone descriptions on GitHub hold the acceptance criteria. Each
open item is one shippable slice (behavior, tests, docs), acceptance after the dash. `[x]` means on
`main` with an evidence path; a partly done item stays `[ ]` and says what is left.

The checklists live in [`docs/roadmap/`](docs/roadmap/README.md), one file per milestone (moved out of
this file on 2026-12-15 so that this manual stays short). Scheduling, picking and landing rules stay
here: [Implementation priority](#implementation-priority) and the [farming protocol](#farming-protocol).
A landing ticks its items in the roadmap file of its milestone.

### Big Step A — Foundation & risk proof *(complete)*
- [x] CMake on Windows/Linux; Vulkan 1.3 offscreen PNG on lavapipe CI; merger prototype; CI.

| Milestone | Roadmap file | Priority track (first) |
|---|---|---|
| V1-M1 Core runtime | [`docs/roadmap/v1-m1-core-runtime.md`](docs/roadmap/v1-m1-core-runtime.md) | CSS typed values (#1807; #1804-#1806 landed); style/capture gaps (#1880-#1883 and #1744 landed) |
| V1-M2 Compiler and animation | [`docs/roadmap/v1-m2-compiler-and-animation.md`](docs/roadmap/v1-m2-compiler-and-animation.md) | element transitions (#1808, #1809, #1810, #1811); hook docs drift (#1794, PR #1795); TSX subset foundations (#1884, #1885; #1887 landed) |
| V1-M3 Backends and shader chain | [`docs/roadmap/v1-m3-backends-and-shaders.md`](docs/roadmap/v1-m3-backends-and-shaders.md) | none |
| V1-M4 Design-time preview and playground | [`docs/roadmap/v1-m4-design-time-preview.md`](docs/roadmap/v1-m4-design-time-preview.md) | none |
| V1-M4 Sub-milestone: studio IDE | [`docs/roadmap/v1-m4-studio-ide.md`](docs/roadmap/v1-m4-studio-ide.md) | none |
| V1-M5 Application framework | [`docs/roadmap/v1-m5-application-framework.md`](docs/roadmap/v1-m5-application-framework.md) | none |
| V1-M6 Data-heavy UI | [`docs/roadmap/v1-m6-data-heavy-ui.md`](docs/roadmap/v1-m6-data-heavy-ui.md) | none |
| V1-M7 Platform breadth and accessibility | [`docs/roadmap/v1-m7-platform-and-accessibility.md`](docs/roadmap/v1-m7-platform-and-accessibility.md) | none |
| V1-M8 Release readiness | [`docs/roadmap/v1-m8-release-readiness.md`](docs/roadmap/v1-m8-release-readiness.md) | none |

## Build & test

Windows (Vulkan SDK required; `VULKAN_SDK` is set):
```powershell
cmake --preset vs2026
cmake --build --preset vs2026-release
ctest --preset vs2026-release
.\build\vs2026\tools\poc\vulkan_offscreen\Release\vulkan_offscreen_poc.exe --out offscreen.png
.\build\vs2026\tools\poc\batched2d\Release\batched2d_poc.exe --backend vulkan --out batched2d.png
.\build\vs2026\tools\poc\batched2d\Release\batched2d_poc.exe --backend null
```

Linux:
```bash
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json \
  ./build/dev/tools/poc/vulkan_offscreen/vulkan_offscreen_poc --out offscreen.png
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json \
  ./build/dev/tools/poc/batched2d/batched2d_poc --backend vulkan --out batched2d.png
./build/dev/tools/poc/batched2d/batched2d_poc --backend null
```

Formatting and linting:
```powershell
.\scripts\format.ps1 -Check
.\scripts\lint.ps1 -BuildDir build\dev
```
```bash
bash scripts/format.sh --check
BUILD_DIR=build/dev bash scripts/lint.sh
```

The manual `cmake -S . -B build ...` path still works; presets are the recommended route.

**Shared Linux build box.** `thnak-remote` is shared by the owner and many agents. Run every build,
test run and measurement there through `~/bin/boxq run --name <agent> --cores <N> -- <cmd>` (use
`-j "$BOXQ_JOBS"`, scratch in `$BOXQ_TMP`), read `~/bin/boxq status` first, use `--exclusive
--timeout <s>` for measurements, and never run `ninja` or benchmarks directly over ssh. See
[docs/guides/shared-build-box.md](docs/guides/shared-build-box.md).

## Where things go

| Area | Path |
|---|---|
| Architecture decisions | `decisions/` — start at [decisions/README.md](decisions/README.md) |
| Documentation map | [`docs/README.md`](docs/README.md) |
| Architecture overview | [`docs/architecture/overview.md`](docs/architecture/overview.md) |
| Module map | [`docs/architecture/module-map.md`](docs/architecture/module-map.md) |
| Getting started | [`docs/guides/getting-started.md`](docs/guides/getting-started.md) |
| Developer guide | [`docs/guides/project-generator.md`](docs/guides/project-generator.md) |
| Developer workflow / protected regions | [`docs/guides/developer-workflow.md`](docs/guides/developer-workflow.md) |
| Project config schema | [`docs/specs/project-config-v1.md`](docs/specs/project-config-v1.md) |
| App identity (display name, icon, id, platform files) | [`docs/specs/app-identity-v1.md`](docs/specs/app-identity-v1.md), [`docs/guides/app-identity.md`](docs/guides/app-identity.md) |
| Code style & build cache | [`docs/guides/code-style.md`](docs/guides/code-style.md) |
| Dependency map | [`docs/specs/dependencies.md`](docs/specs/dependencies.md) |
| Public headers | `include/tessera/` |
| Core primitives | `src/core/` |
| Platform seam | `src/hal/` + `src/platform/{windows,linux}` (`macos`, `android`: post-V1) |
| UI model | `src/ui/` (view, layout, style, animation, text, accessibility) |
| RHI (only GPU seam) | `include/tessera/rendering/rhi/` + `src/rendering/rhi/` |
| Batched 2D renderer | `include/tessera/rendering/gpu/` + `src/rendering/gpu/` |
| Null backend | `src/rendering/null/` |
| Vulkan RHI backend | `src/rendering/backend/vulkan/` |
| WebGPU backend | `src/rendering/backend/webgpu/` |
| Software/headless | `src/rendering/software/` |
| Scene graph / events | `include/tessera/ui/scene/` + `src/ui/scene/` |
| Stylesheet spec | [`docs/specs/stylesheet-v1.md`](docs/specs/stylesheet-v1.md) |
| Runtime config | [`docs/specs/runtime-config-v1.md`](docs/specs/runtime-config-v1.md) |
| Runtime loop / pacing | [`docs/design/game-loop.md`](docs/design/game-loop.md) |
| Dirty rendering | [`docs/design/dirty-rendering.md`](docs/design/dirty-rendering.md) |
| Performance / power | [`docs/design/performance.md`](docs/design/performance.md) |
| Window resize/lifecycle | [`docs/design/window-resize.md`](docs/design/window-resize.md) |
| OS events / foldables | [`docs/specs/os-events-v1.md`](docs/specs/os-events-v1.md) |
| Async runtime | [`docs/design/async.md`](docs/design/async.md) |
| Diagnostics/profiling | [`docs/design/diagnostics.md`](docs/design/diagnostics.md) |
| Diagnostics config | [`docs/specs/diagnostics-config-v1.md`](docs/specs/diagnostics-config-v1.md) |
| Input handler | [`docs/design/input.md`](docs/design/input.md) |
| Renderer design notes | `docs/design/renderer.md`, `docs/design/gpu/`, `docs/design/scene-graph.md`, `docs/design/antialiasing.md` |
| UI model / layout / text / animation | `docs/design/ui-model.md`, `layout.md`, `text.md`, `animation.md`, `animation-runtime/` |
| Responsive / accessibility | `docs/design/responsive.md`, `docs/design/accessibility.md` |
| HAL | [`docs/design/hal.md`](docs/design/hal.md) |
| Mobile integration (post-V1) | [`docs/design/mobile-integration.md`](docs/design/mobile-integration.md) |
| Compiler / IR / component model | [`docs/design/compiler.md`](docs/design/compiler.md), [`docs/specs/ir-v1.md`](docs/specs/ir-v1.md), [`docs/specs/component-model-v1.md`](docs/specs/component-model-v1.md) |
| UI virtualization | [`docs/specs/virtualization-v1.md`](docs/specs/virtualization-v1.md) |
| Designer / Wasm | [`docs/design/designer.md`](docs/design/designer.md) |
| Threading / memory | [`docs/design/threading-and-memory.md`](docs/design/threading-and-memory.md) |
| Memory model / bridges | [`docs/specs/memory-model-v1.md`](docs/specs/memory-model-v1.md), [`docs/design/bridges.md`](docs/design/bridges.md) |
| Buffer config / tunables | [`docs/specs/buffer-config-v1.md`](docs/specs/buffer-config-v1.md), [`docs/guides/tunables.md`](docs/guides/tunables.md) |
| Startup / loading / auth | [`docs/design/startup-and-loading.md`](docs/design/startup-and-loading.md), [`docs/guides/loading-matrix.md`](docs/guides/loading-matrix.md) |
| Resource lifecycle | [`docs/specs/resource-lifecycle-v1.md`](docs/specs/resource-lifecycle-v1.md) |
| Error boundaries | [`docs/specs/error-boundaries-v1.md`](docs/specs/error-boundaries-v1.md) |
| Deep links / activation | [`docs/specs/deep-linking-v1.md`](docs/specs/deep-linking-v1.md), [`docs/guides/deep-linking.md`](docs/guides/deep-linking.md) |
| Automation IDs / headless / audits | [`docs/specs/automation-ids-v1.md`](docs/specs/automation-ids-v1.md), [`docs/specs/headless-automation-v1.md`](docs/specs/headless-automation-v1.md), [`docs/specs/lighthouse-audit-v1.md`](docs/specs/lighthouse-audit-v1.md) |
| Custom native elements / 3D | [`docs/specs/custom-elements-v1.md`](docs/specs/custom-elements-v1.md), [`docs/guides/custom-elements.md`](docs/guides/custom-elements.md) |
| Text editing / forms | [`docs/specs/text-editing-v1.md`](docs/specs/text-editing-v1.md), [`docs/specs/forms-and-validation-v1.md`](docs/specs/forms-and-validation-v1.md) |
| Scroll / gestures / overlays | [`docs/specs/scroll-and-gestures-v1.md`](docs/specs/scroll-and-gestures-v1.md), [`docs/specs/overlays-and-layers-v1.md`](docs/specs/overlays-and-layers-v1.md) |
| Animation / overscroll | [`docs/specs/animation-v1.md`](docs/specs/animation-v1.md), [`docs/design/animation-runtime/`](docs/design/animation-runtime/README.md), [`docs/specs/scroll-and-gestures-v1.md`](docs/specs/scroll-and-gestures-v1.md) |
| View transitions (theme/global effects) | [`docs/specs/view-transitions-v1.md`](docs/specs/view-transitions-v1.md) |
| Navigation / restore / shell / i18n | [`docs/specs/navigation-v1.md`](docs/specs/navigation-v1.md), [`docs/specs/state-restoration-v1.md`](docs/specs/state-restoration-v1.md), [`docs/specs/platform-shell-v1.md`](docs/specs/platform-shell-v1.md), [`docs/specs/i18n-v1.md`](docs/specs/i18n-v1.md) |
| Accessibility / async data | [`docs/specs/accessibility-v1.md`](docs/specs/accessibility-v1.md), [`docs/specs/async-data-v1.md`](docs/specs/async-data-v1.md) |
| Devtools / updates / crash | [`docs/specs/devtools-protocol-v1.md`](docs/specs/devtools-protocol-v1.md), [`docs/specs/updates-and-distribution-v1.md`](docs/specs/updates-and-distribution-v1.md), [`docs/specs/crash-reporting-v1.md`](docs/specs/crash-reporting-v1.md) |
| Cross-check / gaps | [`docs/architecture/app-completeness-cross-check-v1.md`](docs/architecture/app-completeness-cross-check-v1.md), [`docs/architecture/app-completeness-gap-resolutions-v1.md`](docs/architecture/app-completeness-gap-resolutions-v1.md) |
| Resources / services / security | `docs/design/resources.md`, `docs/design/services/`, `security.md` |
| Testing / goldens | [`docs/guides/testing.md`](docs/guides/testing.md), [`docs/specs/golden-tests-v1.md`](docs/specs/golden-tests-v1.md) |
| Build / packaging | [`docs/design/build-and-packaging.md`](docs/design/build-and-packaging.md), [`docs/guides/packaging.md`](docs/guides/packaging.md) |
| Glossary | [`docs/reference/glossary.md`](docs/reference/glossary.md) |
| Batched2D demo | `tools/poc/batched2d/` |
| Compiler frontend/IR/codegen | `src/compiler/{analyzer,rules,ir,codegen}/` |
| Design-time viewer | `designer/{web,native}/` |
| Tests | `tests/{unit,gpu,integration,golden,fixtures,benchmarks}/` |
| PoCs / demos | `tools/poc/`, `samples/` |

## Code conventions

Style guide: [`docs/guides/code-style.md`](docs/guides/code-style.md) (ADR-015, ADR-038). The
rules below are review-blocking unless a documented exception exists.

- **C++23** ([ADR-038](decisions/ADR-038-cpp23-baseline.md)); `std::expected<T, Error>` is the
  error type for recoverable hot paths.
- **Files:** soft limit 300 lines, hard limit 500; one primary type per header. No exceptions to
  the hard limit except the Phase 0 PoC targets listed in the definition of done.
- **Naming:** `tessera::lower_case` namespaces, `PascalCase` types, `snake_case` functions and
  variables, `snake_case_` members, `kPascalCase` constants, `TESSERA_UPPER_SNAKE` macros.
- **Headers:** `#pragma once`; include what you use; no `using namespace` in headers; no
  Vulkan/WebGPU/third-party headers in public UI headers.
- **Errors/ownership:** exceptions at boundaries, `std::expected` for recoverable hot paths;
  `unique_ptr` for ownership, `shared_ptr` only for genuinely shared lifetime.
- **Hot paths:** no RTTI/reflection, hidden allocations, blocking calls, or per-frame resource
  creation; comments explain **why**, not what.
- **Tests:** every behavior change gets a deterministic test; one component per test file; no
  wall clock, network, system fonts, random ids, or real-GPU baselines.
- **Formatting/linting:** `.clang-format` (LLVM base, 4 spaces, 100 cols, pointer left) and
  `.clang-tidy`. Run `scripts/format.* --check` and `scripts/lint.*`; CI enforces both.
- **Warnings:** `TESSERA_WARNINGS_AS_ERRORS=ON` by default (`-Werror`/`/WX`). Do not add a
  blanket suppression; fix the warning or suppress the narrow third-party source.
- **Build cache:** small translation units, stable public headers, no unity builds, no PCH of project headers;
  `TESSERA_USE_COMPILER_CACHE=ON` auto-detects sccache/ccache. `TESSERA_PRECOMPILE_STD_HEADERS` (ON by
  default on native host builds, OFF for cross, mobile and wasm, and when ccache is shared across
  checkouts) gives every first-party target one
  shared std-only PCH per compile-flag group (`cmake/PrecompileStdHeaders.cmake`, nothing to add for
  a new target). The compiler-time libraries build at `-O2` in optimised builds
  (`TESSERA_FAST_COMPILER_BUILD`, ON by default, `cmake/CompilerOptimization.cmake`); runtime targets
  and generated apps keep `-O3`. A PCH hides a
  missing standard include, so include what you use anyway: the `header-self-containment` CI job compiles every
  public header alone, and `python scripts/check_header_self_contained.py` runs it locally.
- **Project config:** `tessera.json` schema v1 (ADR-014); see
  [`docs/specs/project-config-v1.md`](docs/specs/project-config-v1.md) and
  [`docs/guides/project-generator.md`](docs/guides/project-generator.md).
- **Shaders:** GLSL → SPIR-V via `glslc`; SPIR-V is the source of truth for Vulkan. No runtime
  shader compilation in production.

### Documentation rules

Documents are part of the deliverable, not an afterthought. One topic per file; normative rules
live in one place and are linked, not copied.

| Type | Location | Purpose |
|---|---|---|
| Architecture | `docs/architecture/` | cross-cutting structure, ownership, gaps |
| Normative spec | `docs/specs/` | exact contracts, schemas, invariants |
| Design note | `docs/design/` | rationale, subsystem design |
| Guide | `docs/guides/` | task-oriented instructions |
| Reference | `docs/reference/` | glossary/terms |
| ADR | `decisions/` | contentious decisions and consequences |

- **Size:** target 400 lines, hard limit **600 lines**. A topic over 600 lines becomes a folder
  with a `README.md` index and linked parts (see [`docs/design/gpu/`](docs/design/gpu/README.md)).
- **Index:** every new, moved, or renamed doc updates [`docs/README.md`](docs/README.md); every
  new ADR carries the metadata block and updates the generated index/graph in
  [`decisions/README.md`](decisions/README.md) plus its area decision register under
  [`decisions/registers/`](decisions/registers/README.md)
  (`python3 -B scripts/gen_adr_index.py --write`). ADR metadata is mutable; decision text changes
  only through a new ADR. Open questions and recorded decisions live in the area registers; update
  the matching entry in the same change as its source doc. The `decisions` gate
  (`scripts/check_decisions.py`) validates statuses, relations, cycles, generated blocks and
  register coverage.
- **Links:** use relative links; headings are stable; no orphan docs; code fences must balance.
- **Single source:** specs are normative, design docs explain, ADRs record decisions; do not
  duplicate a rule in multiple docs.
- **New subsystem:** add a design note; add an ADR if the decision is contentious or hard to
  reverse; update the versioning spec when a new artifact/format is introduced.
- **Change scope:** docs-only changes still need the link/index/fence/size checks; behavior
  changes update the affected docs and tests in the same change.

## Definition of done (every change)

- [ ] Builds with `TESSERA_WARNINGS_AS_ERRORS=ON` on Windows and Linux, and the WebGPU/Wasm lane
      stays green (the gating lanes of "V1 platform scope and CI policy"; macOS, Android and iOS
      are advisory).
- [ ] Unit/integration tests pass (`ctest`).
- [ ] Vulkan paths run clean under validation layers (debug builds).
- [ ] No new dependency without entries in `docs/specs/dependencies.md` and
      `THIRD_PARTY_NOTICES.md`.
- [ ] Static link check passes: no unexpected third-party dynamic libraries (ADR-012).
- [ ] New source files carry `SPDX-License-Identifier: MIT`.
- [ ] `scripts/format.* --check` passes; clang-tidy reports no new warnings in changed files.
- [ ] Files stay under the 300/500-line soft/hard limits (ADR-015). Phase 0 PoC targets
      (`tools/poc/vulkan_offscreen`, `offscreen_renderer.cpp`) are exempt until retired.
      `scripts/check_source_size.py` enforces it (gate `source-size`): a new over-limit file, or any
      file that grows past its count in `scripts/source-size-baseline.txt`, fails; the baseline only
      accepts a lower number (`--update` refuses to raise one).
- [ ] Docs are updated/indexed; relative links and code fences are valid; no doc exceeds the
      600-line hard limit (target 400). New ADRs are in `decisions/README.md`.
- [ ] Generator/config changes update `docs/guides/project-generator.md` and the schema.
- [ ] If it touches protected regions: idempotency test updated.
- [ ] If it touches rendering: a golden test or a manual visual check is recorded.
- [ ] If it touches dirty state: dirty-only and full-redraw output are equivalent.
- [ ] If it touches pacing: frame-cap/vsync/VRR fallback behavior is recorded.
- [ ] If it touches power/idle: a static scene produces zero presents/submissions after settling.
- [ ] If it touches window/resize: synthetic resize/DPI/lifecycle tests pass per platform. On a machine with a GPU, also run `scripts/gpu_tests.ps1 -Repeat 3` (hosted CI skips the window tests; see `docs/guides/real-gpu-ci.md`).
- [ ] If it touches OS events/foldables: synthetic fold/posture/display scripts pass.
- [ ] If it touches async: no blocking UI wait; cancellation/shutdown/queue-overflow tests pass.
- [ ] If it touches diagnostics: disabled paths add no measurable cost; redaction tests pass.
- [ ] If it touches buffers/tunables: schema/min/max/step/budget validation passes; user
      settings are bounded; golden output is unaffected by buffer sizes.
- [ ] If it touches startup/loading/auth: budgets and failure/offline paths are tested; no UI
      thread blocking; loading/auth screens are accessible.
- [ ] If it touches resources: lazy/preload/lease/unload/eviction tests pass; no unload of
      active/pinned resources; no leak/thrash under route churn.
- [ ] If it touches error boundaries/exceptions: fallback/retry/nested/async/event/fallback-
      failure/loop/redaction/cleanup tests pass; no throw across threads/FFI; no silent catch.
- [ ] If it touches deep links/activation: cold/warm/single-instance/auth/malformed/oversized/
      file-association/browser-fallback tests pass; no secrets in URLs/logs; no shell execution.
- [ ] If it touches automation/headless/audits: numeric ID manifest is deterministic; snapshot/
      action/trace/audit schemas pass; golden/GPU separation; audit disabled adds no cost.
- [ ] If it touches custom elements/3D: manifest/prop/event/shader validation, compile-time
      registry, leaf/reuse rule, element input/capture/custom events, offscreen/inline and
      unit/structural/golden/GPU-smoke tests pass; no raw backend/OS handles or runtime shaders.
- [ ] If it touches text editing/forms: grapheme/bidi/IME/selection/undo/clipboard/secure fields,
      sync/async validation, focus-first-invalid, accessibility and headless tests pass.
- [ ] If it touches scroll/gestures/overlays: nested scroll/gesture arena, snap/sticky/anchoring,
      modal focus/back/dismiss, anchoring/clamping and goldens/headless tests pass.
- [ ] If it touches animation/overscroll: fixed-step sampling, reduced motion, interrupt/retarget,
      overscroll resistance/spring-back, no offset/layout/ID change, goldens/headless tests pass.
- [ ] If it touches view transitions/global effects: lifecycle/interrupt/skip-reason, reduced-motion/
      power downgrade, texture budget/leak, manifest validation, goldens at fixed progress, and
      zero presents after finish pass; no runtime shaders.
- [ ] If it touches navigation/restore/shell/i18n/a11y/data: route/back/deep-link/restore
      versioning, clipboard/DnD/dialog permissions, locale/RTL, semantics, cache/offline tests pass.
- [ ] If it touches devtools/updates/crash: local-only devtools, signed/staged/rollback updates,
      symbolicated/redacted crash reports, and release-disabled devtools tests pass.

## Current focus

**Priority (2026-12-17):** [Implementation priority](#implementation-priority) decides the order:
milestone order, priority tracks (CSS in M1, element transitions in M2) first, then the structural
refactors; the accepted ADRs 138 to 141 open their items as their PRs merge. Farm order below follows it.

**Implemented on `main`:** the B1 renderer (RHI, null and Vulkan backends, batched 2D, scene
graph); the B2 runtime (fixed-step loop, clocks, pacer with scripted refresh changes, async
executors and tasks, input with focus and capture, dirty flags, damage and redraw plans, per-node
paint caches, the stylesheet engine with layers/media/supports, the layout engine, the
FreeType/HarfBuzz/SheenBidi text stack with an opt-in ICU, the animation and transition runtime with
springs and end events, structured diagnostics, lavapipe and CPU goldens, virtualization with a
scene-side scroll event, automation ids and the headless harness); B3 windows and swapchains on
Win32 and X11 with device-loss recovery, host-owned caret blink, occluded/minimized pause and a
single timeline semaphore pacing frame submits; adaptive quality end to end (controller, render-scale
consumer with a bit-identical scale-1.0 path, present-cap divisors over a real HAL display-refresh
query); the Big Step C compiler (TSX front end, IR, codegen, forms, virtual lists, animated values,
cross-file props type aliases, stable component identity, synthesized vector payloads with a
composable asset bundle);
both ADR-048 blob artifacts (compiled stylesheets registered in import-graph order under
`@layer tessera-ui`, and the embedded theme asset loaded without parsing); in-tree UIA and AT-SPI2
bridges not yet installed in a host; and the first WebGPU slice (unbuilt on host).

**Farm order (2026-12-17):** work the lowest-numbered open milestone, priority tracks first
([Implementation priority](#implementation-priority)). Open items per milestone live in
[`docs/roadmap/`](docs/roadmap/README.md); do not restate counts here.

- **V1-M1 and V1-M2 are open, not complete.** M1 holds #1807 (#1804-#1806 landed); #1883 and
  #1744 landed; M2 holds the
  element-transition track (#1808-#1811, `layout-animation` slices of #1809 are landing), the TSX subset
  foundations (#1884, #1885; #1887 landed) and #327's
  `emit_expr.cpp` / `emit_node.cpp` split (gate landed in #340). Earlier M2 closures stand: the
  ADR-040 one-path migration (#218, #219), #211 and #158.
- **V1-M3, M6 and M8 have no open roadmap items.** V1-M3 closed with #159 (shader manifest, opt-in
  cross-compile, the `shader-cross` job in `.github/workflows/linux.yml`).
- **V1-M4 and M5 run after M1/M2 are drained**, or in parallel only when a lane would otherwise sit
  idle. M4: every P0-P7 stage has landed, as have the studio shell (ADR-054, #422), live edit (#444),
  device profiles (#445-#448), the workbench (W0-W5, PR #586) and the studio mock services (#434).
  What is left is the IDE work in #584 (W5b-W9, #516, #567-#583, #589, #590), the canvas viewport
  work (#690), the fold-hinge overlay (#433) and the last three MCP tools (#396). M5 is unblocked
  (ADR-050 is Accepted); AF1 (#173) may start.
- **V1-M7** has one open item (#187 has the #156 display/event seam it needed).
- **Structural refactors** (#1853, #1854, #1851) run beside the milestones under the limits in
  Implementation priority.

**Studio front end (ADR-054, accepted 2026-11-16).** The hosted studio's chrome is React 19 +
TypeScript built by Vite over the static Wasm host page; React renders the chrome only and the engine
still draws just the preview canvas. The conversion landed in #422 (PR #426) over #392's merged
three-view shell (PR #420), and everything after — #391, #171's panes, #408, #387-#390, the
workbench — builds on it. Design-time mock services are `*.mock.ts` project files run in a sandboxed
studio worker and never in the engine ([ADR-055](decisions/ADR-055-studio-mock-services.md)); the
studio-side half ships, the engine-visible half waits on the ADR-050 service seam. Both are
design-time only: no JS/React runtime enters a production app binary ([ADR-024](decisions/ADR-024-native-first-boundaries.md),
non-negotiable 7), and Node/npm stays out of the native build.

**V1 gaps added 2026-11-13 (ready now):** #226, #227, #229, #230, #231 and #235 (front end, style and
paint gaps that make V1 look unfinished), #228 (multi-window refactor, before AF6), #232, #233,
#222, and the library stage 0 items #234, #237 and #238. #226, #229 and #231 touch the IR and the
front end, so land them one at a time. Stage 0 is closed (#239), so #236, #240 and #223 are unblocked.
`src/compiler/codegen/CMakeLists.txt` carries the goldens and fixture wiring of every migrated
codegen family, so a lane adding a family edits it alone.

**Motion timeline / FlowFigure (ADR-135) — follow-up list closed 2026-12-11.** Landed:
Timeline/MotionPath/players, MotionFigureHost and FlowFigureHost, the FramePipeline TickHost
seam, PaintHookMux, AppHost registration forwarding, TSX `<FlowFigure>` lowering + codegen +
compiled-runtime test, real Step `via` resolution, the dominant-axis orthogonal router, node
image/vector/gradient/pattern/chart payloads and task labels, multiline labels/cues, opt-in
`FlowFigureFit::Contain`, curved and Catmull-Rom smooth routes, painter-level dashes,
one-step orthogonal avoidance, host interaction (node hit testing, click-to-seek, proportional
drag scrubbing, hover ring) and per-step ARIA announcements. The stale ADR branch PR #1634 is
closed/superseded, `docs/design/flow-figure.md` matches the landed surface, and the public-API
baseline does scan `app/host.hpp` (member methods are intentionally unrecorded by gate policy).
Intentionally deferred, each needing its own design decision before work starts: exposing
per-node access children (the a11y snapshot builder walks real scene nodes only), arbitrary
spline controls beyond Catmull-Rom waypoints and portal cubics, full automatic edge avoidance
beyond the one-step heuristic, and responsive recompile/re-measure at a new size.

The detailed history of what landed and why is in
[`docs/architecture/implementation-log.md`](docs/architecture/implementation-log.md). Keep the B1
RHI, batched 2D renderer and scene graph stable.

# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

`AGENTS.md` is the authoritative operating manual (non-negotiables, Big Step roadmap, definition of done, full docs table). Read it first; this file only adds the commands and the big picture.

## Status

Pre-alpha. Big Steps A-C and the B2 runtime are largely on `main` (RHI = render hardware interface, Vulkan batched 2D, scene graph, runtime, compiler); scheduling is by V1 milestone, and the current priorities (CSS and element-transition tracks, then structural refactors) are in [AGENTS.md, Implementation priority](AGENTS.md#implementation-priority). Big Steps A-F are defined in [AGENTS.md, Big Steps](AGENTS.md#big-steps-group-work-dont-micro-step) (stylesheet engine → layout → input → fixed-step loop → dirty rendering → pacing → power → async → diagnostics → text → lavapipe goldens, where lavapipe is Mesa's software Vulkan driver and a golden is a deterministic reference image). The B2 foundation is started: fixed-step accumulator (`src/runtime/fixed_step.*`), clock interface + deterministic `ManualClock` (`src/runtime/clock.*`), `RuntimeLoop` render-on-demand/wake state (`src/runtime/runtime_loop.*`), `FramePacer` deadline scheduling (`src/runtime/frame_pacer.*`), normalized input queue/coalescing (`src/ui/input/`), pointer input-to-scene dispatch + capture (`src/ui/scene/input_dispatch.cpp`), scene dirty flags (`include/tessera/ui/dirty.hpp`, `src/ui/scene/node.cpp`), pruned dirty collect/clear (`src/ui/scene/dirty_pass.cpp`), damage accumulation (`src/rendering/damage/damage.cpp`), CSS tokenization (`src/ui/style/syntax/tokenizer.cpp`), the tolerant stylesheet AST parser (`src/ui/style/syntax/parser.cpp`), selector parsing/specificity (`src/ui/style/selector/selector.cpp`), matching/indexing (`src/ui/style/selector/selector_match.cpp`), cascade/computed-style/inheritance (`src/ui/style/properties/cascade.cpp`), the top-level stylesheet pipeline (`src/ui/style/stylesheet/compiled_stylesheet.cpp`), the property registry (`src/ui/style/properties/property_registry.cpp`), media query evaluation (`src/ui/style/query/media_query.cpp`), keyframes parsing (`src/ui/style/syntax/keyframes.cpp`), `@layer`/`Theme` precedence, the formatting-context layout engine (`src/ui/layout/context/`, flex, block, grid, table and leaf contexts), the text measurement seam + deterministic stub (`src/ui/text/`) with font metrics provider and line boxes wired into the layout engine's measure callback, FreeType glyph rasterization, a bounded glyph atlas, and atlas-quad text batching (`src/ui/text/render/`), layout-box application to scene bounds (`src/ui/layout/apply_layout.cpp`), paint-time pixel edge snapping (`src/ui/layout/pixel_snap.cpp`), dirty-scene damage derivation (`src/ui/layout/damage_pass.cpp`), previous-bounds damage tracking (`src/ui/layout/damage_tracker.cpp`), damage-to-scissor redraw plans + full-redraw policy (`src/rendering/damage/redraw_plan.cpp`), `@supports` evaluation (`src/ui/style/properties/supports.cpp`), CSS color parsing/interpolation (`src/ui/style/color/color.cpp`), fixed-step keyframe sampling (`src/ui/animation/keyframes.cpp`), animation shorthand/longhand parsing (`src/ui/animation/animation_shorthand.cpp`), keyframe lookup/batch starts (`src/ui/animation/animation_start.cpp`) and computed-style starts, idempotent ensure, removal sync, and play-state updates (`src/ui/animation/animation_style.cpp`), the active animation runtime with retained fills, callback-safe completion, post-callback sampling, reduced-motion clamping, pause/resume, and target/name state/pause/stop/restart (`src/ui/animation/runtime.cpp`; runtime design in `docs/design/animation-runtime/`), a runtime-loop wake bridge (`src/ui/animation/loop_bridge.cpp`), per-frame animation/dirty/damage/redraw orchestration (`src/ui/frame/frame_pipeline.cpp`), easing curves (`src/ui/animation/easing.cpp`), the spring integrator + runtime (`src/ui/animation/spring.cpp`, `src/ui/animation/spring_runtime.cpp`), shared property dirty mapping (`src/ui/animation/property_dirty.cpp`), animation-to-style overlays (`src/ui/animation/style_overlay.cpp`), transition shorthand/longhand parsing (`src/ui/animation/transition.cpp`) plus matched starts, computed-style diffs, and target/property supersession (`src/ui/animation/transition_runtime.cpp`), the bounded text measurement cache (`src/ui/text/text_measure_cache.cpp`), wired into the layout engine's measure callback, plus async cancellation callbacks/ManualExecutor/completion-queue primitives (`src/runtime/async.cpp`), drained by `RuntimeLoop` each tick, plus the Stage scene core, catalog, element builder, tier selection and Tier 0 CPU projection (`src/stage/`, ADR-126; GPU tiers not started), plus frame diagnostics counters (`src/runtime/diagnostics.cpp`) and a structured diagnostics core (`src/diagnostics/`: bounded logger with redaction + atomic metrics registry). The Windows lane is unblocked: `/utf-8` for MSVC, `FrameFailureGuard` bounding frame failures (no unbounded `--frames` run), slots skipped until `is_complete()` instead of a fence wait on the UI thread, and `OutOfDate` recreating the swapchain at the window size; package imports resolve through `PackageRoot`s in `lower_project`, tessera.json `packages`, and import-following in the driver (#70); the window driver idles on the pacer deadline (`include/tessera/app/idle_policy.hpp`), presents only on damage, and drains in-flight work at teardown without `wait_idle()`. Much of the repo (`docs/specs/`, `docs/design/`, `decisions/`, index at [decisions/README.md](decisions/README.md)) is design documentation for subsystems not yet implemented; check the code before assuming a documented feature exists. Keep the B1 RHI, batched 2D renderer, and scene graph stable.

## Execution loop

Work continuously, not stop-and-wait. A parallel clone can ship the same idea; keep a green `main`
and land verified increments.

- **One Big Goal per cycle**, picked by [AGENTS.md, Implementation priority](AGENTS.md#implementation-priority): milestone order, priority tracks first; checklists in [`docs/roadmap/`](docs/roadmap/README.md). Implementation comes before new design documents.
- **Split into testable slices**; each slice = behavior + tests + docs.
- **Commit every green slice locally** (model → algorithm → integration → tests/docs) and never leave
  green work uncommitted, but **push once per complete landing**: a whole issue or family, verified
  locally first. CI is scarce; no thin pushes, no work in progress, no docs-only pushes (see
  [AGENTS.md, Landing size and CI load](AGENTS.md#landing-size-and-ci-load)).
- **After a commit, take the next slice automatically**; only stop for destructive/ambiguous
  decisions, blocked external CI, or context exhaustion.
- On context exhaustion: commit the current green slice and write the exact next slice in
  Current focus.

A commit is a checkpoint, not a finish line.

## Commands

Presets live in `CMakePresets.json` (`dev` = Ninja Debug, `release`, `ci`, `vs2026`, `vs2022`). Windows needs the Vulkan SDK (`VULKAN_SDK` set).

```powershell
cmake --preset vs2026
cmake --build --preset vs2026-release
ctest --preset vs2026-release
ctest --preset vs2026-release -R scene_graph      # single test (names: merger_unit, rhi_null, scene_graph, scene_dirty, fixed_step, batched2d, ...)
.\build\vs2026\tools\poc\batched2d\Release\batched2d_poc.exe --backend vulkan --out batched2d.png
.\build\vs2026\tools\poc\batched2d\Release\batched2d_poc.exe --backend null
.\scripts\format.ps1 -Check
.\scripts\lint.ps1 -BuildDir build\dev
```

Linux: same with `--preset dev` (links with mold, else lld, else the system linker: `-DTESSERA_LINKER=default|mold|lld` to force one); Vulkan runs headless via Mesa lavapipe (a software Vulkan ICD, i.e. installable client driver, selected with `VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json`). Use `bash scripts/format.sh --check` and `BUILD_DIR=build/dev bash scripts/lint.sh` (clang-tidy needs the Ninja `compile_commands.json`).

Unit tests are registered in `tests/unit/CMakeLists.txt` with `tessera_add_test_executable()` (`cmake/TesseraTesting.cmake`), one executable per test file (`*_tests.cpp`); shared test code is a library the tests link, never re-listed sources (`scripts/check_duplicate_sources.py` fails CI on a source compiled by two targets). GPU tests live under `tests/gpu/` and are registered in `tests/gpu/CMakeLists.txt`.

## Architecture (big picture)

Pipeline: JSX/TSX → (Tier-1 React rules, Tier-2 `bind::` extractor; see [docs/design/compiler.md](docs/design/compiler.md)) → **IR** (intermediate representation, [docs/specs/ir-v1.md](docs/specs/ir-v1.md)) → C++ codegen → native app. The same C++ engine also compiles to Wasm (WebAssembly) + WebGPU for design-time preview. Production has no JS/React runtime.

- **Compiler** (`src/compiler/{analyzer,rules,ir,codegen}`): codegen consumes IR only, never the parser AST. Developer C++ belongs in a developer-owned class derived from a generated `gen::<Component>Base<Self>` ([ADR-040](decisions/ADR-040-generated-base-and-developer-class.md), which supersedes ADR-008). One path only: the generated base is regenerated wholesale, the developer class is scaffolded once and never rewritten, and a missing `bind::` member is a compile error. The legacy protected-region output, the merger (`src/compiler/merger`) and `EmitMode` are deleted.
- **Rendering**: `include/tessera/rendering/rhi/` + `src/rendering/rhi/` is the *only* seam to a GPU API. Backends: `src/rendering/backend/{vulkan,webgpu}` and `src/rendering/null` (deterministic command tests). The batched 2D renderer (`include/tessera/rendering/gpu/`, `src/rendering/gpu/`) sits on the RHI. Vulkan is native; WebGPU is Wasm-only — never Vulkan in Wasm.
- **UI** (`src/ui/{view,layout,style,scene,text,animation,...}`): scene graph with hit-testing and W3C capture/target/bubble events; a native formatting-context layout engine, a CSS-compatible stylesheet engine, dirty-flag domains (style/layout/paint/render; see [docs/design/dirty-rendering.md](docs/design/dirty-rendering.md)).
- **HAL/platform** (`src/hal`, `src/platform/*`): OS specifics are normalized here; UI code sees `WindowMetrics`, never window handles or swapchains ([ADR-020](decisions/ADR-020-window-resize-and-lifecycle.md), window resize and lifecycle).
- **Goldens**: pixel goldens come from lavapipe/CPU rasterizer only, never a real GPU.

## Constraints that bite when coding

- Static linking of third-party libs (no LGPL/GPL); MIT project license. New dependency → entries in `docs/specs/dependencies.md` and `THIRD_PARTY_NOTICES.md`.
- Never block the UI thread (no `vkWaitForFences`/`vkDeviceWaitIdle`, blocking I/O); no detached tasks; static UI must idle with zero presents.
- No hidden allocations or RTTI on frame/hot paths; exceptions at boundaries, `std::expected` for recoverable hot paths; never throw across threads/FFI.
- Shaders are GLSL → SPIR-V via `glslc`; no runtime shader compilation in production.

## Code style

Source of truth: [docs/guides/code-style.md](docs/guides/code-style.md) (ADR-015, ADR-038), summarized in [AGENTS.md](AGENTS.md#code-conventions).

- **C++23** everywhere; `std::expected<T, Error>` for recoverable hot paths.
- **Files:** soft 300 / hard 500 lines, one primary type per header; split by responsibility. Phase 0 PoC targets are the only hard-limit exceptions.
- **Naming:** `PascalCase` types, `snake_case` functions/variables, `snake_case_` members, `kPascalCase` constants, `TESSERA_UPPER_SNAKE` macros.
- **Headers:** `#pragma once`, include what you use, no `using namespace` in headers, no GPU/third-party headers in public UI headers.
- **Errors/ownership:** `unique_ptr` for ownership, `shared_ptr` only for genuinely shared lifetime; no RTTI/reflection or hidden allocations on hot paths.
- **Comments:** explain why, not what; no commented-out code.
- **Format/lint:** run `scripts/format.* --check` and `scripts/lint.*`; CI enforces `.clang-format` and `.clang-tidy`.
- **Warnings:** `TESSERA_WARNINGS_AS_ERRORS=ON` by default (`-Werror`/`/WX`); fix warnings instead of suppressing them, except narrow third-party `-w`/`/W0` sources.
- **Tests:** deterministic, one component per file, no wall clock/network/system fonts/random ids; GPU tests live in `tests/gpu/` and goldens in `tests/golden/gpu/`.

## Documentation rules

Source of truth: [AGENTS.md](AGENTS.md#documentation-rules) and [docs/README.md](docs/README.md).

- Stage docs by type: `docs/architecture/`, `docs/specs/` (normative), `docs/design/` (rationale), `docs/guides/` (how-to), `docs/reference/`, `decisions/` (ADR).
- **Size:** target 400 lines, hard limit **600 lines**. Over 600 → a folder with a `README.md` index and linked parts (see `docs/design/gpu/`).
- Update [docs/README.md](docs/README.md) for every add/move/rename; update [decisions/README.md](decisions/README.md) for every ADR.
- Use relative links; keep headings stable; no orphan docs; code fences must balance.
- One normative source per rule; design docs explain and link instead of copying.
- New subsystem → design note; contentious/hard-to-reverse decision → ADR; new artifact/format → versioning spec.
- Docs-only changes still run the link/index/fence/size checks.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) for setup, build/test commands, branch/commit style, PR checklist, and the docs/code rules above. The canonical remote is <https://github.com/thnak/Tessera.git>.

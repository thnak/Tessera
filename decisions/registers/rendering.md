# Rendering decision register

One living entry point for rendering decisions. [decisions/README.md](../README.md) holds the
ADR index, metadata schema and status rules; the [register index](README.md) links every
area. The generated block lists every ADR whose metadata `Area` is `rendering`, grouped by status,
with supersede/amend links already resolved (do not chain-walk superseded decisions). The
block is maintained by `python3 -B scripts/gen_adr_index.py --write` and checked by the
`decisions` gate; never edit it by hand.

<!-- generated:register-decisions:start -->
### In force

- [ADR-001](../ADR-001-vulkan-1-3-baseline.md) — Vulkan 1.3 as the native rendering baseline — **Implemented**.
- [ADR-002](../ADR-002-webgpu-dawn-for-wasm.md) — WebGPU (Dawn) for design-time Wasm, separate from the Vulkan backend — **Implemented** (amended by ADR-046).
- [ADR-003](../ADR-003-thin-rhi-and-batched-2d-renderer.md) — Thin RHI plus a batched 2D renderer — **Implemented** (amended by ADR-072, ADR-146).
- [ADR-004](../ADR-004-buy-vector-path-rasterization.md) — Buy vector path rasterization (ThorVG or Skia Graphite), do not write it in V1 — **Implemented** (amended by ADR-057, ADR-071).
- [ADR-006](../ADR-006-text-stack.md) — Text stack — FreeType, HarfBuzz, SheenBidi, ICU — **Implemented**.
- [ADR-011](../ADR-011-shader-authoring-and-cross-compilation.md) — Shader authoring and cross-compilation (Vulkan SPIR-V + WebGPU WGSL) — **Implemented** (amended by ADR-049).
- [ADR-028](../ADR-028-custom-native-elements.md) — Custom native elements, low-level rendering, and element input — **Implemented**.
- [ADR-049](../ADR-049-backend-extensibility.md) — Backend extensibility: RHI versioning, shader sources for non-Vulkan backends, community backends — **Implemented** (amends ADR-011).
- [ADR-053](../ADR-053-native-metal-backend.md) — macOS and iOS use a native Metal backend (supersedes ADR-010 items 2, 3 and 5) — **Implemented** (supersedes ADR-010).
- [ADR-057](../ADR-057-vector-paths-thorvg-default-and-exit.md) — Vector paths — ThorVG on by default, with a measured exit to an in-house rasterizer — **Implemented** (amends ADR-004; amended by ADR-071).
- [ADR-068](../ADR-068-clip-state-in-a-storage-buffer.md) — Clip state in a storage buffer: arbitrary clip shapes for `clip-path` — **Implemented** (amended by ADR-076).
- [ADR-071](../ADR-071-gpu-compute-tile-rasterizer.md) — A GPU compute tile rasterizer for vector paths — **Accepted** (amends ADR-004, ADR-057).
- [ADR-072](../ADR-072-rhi-copy-buffer-to-texture.md) — RHI 1.17, copy a buffer into a texture inside a command list — **Implemented** (amends ADR-003).
- [ADR-076](../ADR-076-per-fragment-gradients.md) — Per-fragment gradients, RHI 1.20 — **Implemented** (amends ADR-068).
- [ADR-084](../ADR-084-native-d3d12-backend.md) — Windows gets a native Direct3D 12 backend (Tier 3 first) — **Implemented**.
- [ADR-093](../ADR-093-developer-authored-native-subtree.md) — Developer-authored native subtree for a component of known anatomy — **Implemented**.
- [ADR-146](../ADR-146-frame-graph-and-os-compositor.md) — A frame graph above the RHI replaces the four hand-written frame paths; OS compositor layers for special surfaces — **Accepted** (supersedes ADR-083; amends ADR-003, ADR-018, ADR-020).

### Proposed

- [ADR-126](../ADR-126-stage-3d-scene-component.md) — Stage, a tiered 3D scene component with a declarative three.js-style TSX API — **Proposed**.
- [ADR-137](../ADR-137-gpu-external-memory-interop.md) — Vendor-neutral GPU external memory and semaphore interop in the RHI; vendor compute stays in developer services — **Proposed**.
- [ADR-150](../ADR-150-d3d11-and-old-device-fallback.md) — Old-device fallback: a reduced-feature Direct3D 11 backend, software fallback first — **Proposed**.

### Superseded or withdrawn

- [ADR-083](../ADR-083-persistent-frame-target.md) — Persistent frame target, composited into the swapchain — **Superseded** (superseded by ADR-146; amends ADR-018, ADR-020).
<!-- generated:register-decisions:end -->

## Open questions and recorded decisions

The entries below are the `Open questions` sections of the rendering specs and design notes,
copied from the old repo-wide register. `_resolved_` marks a recorded V1 decision;
`_DEFERRED_` marks a decision that waits on the stated trigger; `_superseded_` points at a
later ADR. Answer the question in its source document first, then update its entry here in
the same change, or record an ADR and link both places.

**[`docs/specs/custom-elements-v1.md`](../../docs/specs/custom-elements-v1.md#14-open-questions)**

- **specs/custom-elements-v1.md#1** — Overlays above inline 3D go through OverlayHost; 2D content inside an inline element stays rejected; painter order is 2D, inline, 2D. _resolved; custom-elements-v1.md section 7.2; overlays-and-layers-v1.md section 8.1._
- **specs/custom-elements-v1.md#2** — V1 allows direct and instanced draws (compute only where the RHI reports the capability); no indirect draw or ray tracing. _resolved; custom-elements-v1.md section 6; gpu/rhi.md defers bindless and indirect._
- **specs/custom-elements-v1.md#3** — Samples are 1 or 4; software and lavapipe goldens stay 1-sample, and 4x is covered by GPU smoke only, not by images. _resolved; antialiasing.md section 2.1 (no 4x image golden)._
- **specs/custom-elements-v1.md#4** — Stays forbidden: elements see only the RHI public API; a missing capability is added to the RHI plus a manifest gate, never a backend escape. _resolved; ADR-028; AGENTS.md non-negotiable 3 (thin RHI)._
- **specs/custom-elements-v1.md#5** — Variants are build-time SPIR-V and WGSL permutations listed in the manifest; no runtime shader source or reload; Vulkan-only features need a WGSL fallback. _resolved; shader-manifest-v1.md section 4; ADR-011._
- **specs/custom-elements-v1.md#6** — partId is an element-declared, stable u32 per part, listed in automation.manifest.json under its uiId, and never used as a global id. _resolved; automation-ids-v1.md section 5.1._
- **specs/custom-elements-v1.md#7** — JSX props and state own app state; element-local renderer state is internal and only leaves through snapshot/on_test_command in the declared format. _resolved; custom-elements-v1.md sections 9 and 11.5._
- **specs/custom-elements-v1.md#8** — Every element shader ships GLSL-to-SPIR-V and WGSL from the same manifest; a feature WGSL cannot express needs a fallback or the element is declared WebGPU-unsupported. _resolved; shader-manifest-v1.md section 4; ADR-002._
- **specs/custom-elements-v1.md#9** — Out of V1: one window and one surface per device, resources owned per device. Trigger: multi-window HAL/swapchain path (Big Step F). _DEFERRED; ADR-020; Big Step F in AGENTS.md._
- **specs/custom-elements-v1.md#10** — Custom passes appear in the existing frame counters and trace spans (element.render with uiId/componentId); no GPU timestamp queries in V1. _resolved; ADR-022; custom-elements-v1.md section 11.5._

**[`docs/design/text.md`](../../docs/design/text.md#12-open-questions)**

- **design/text.md#1** — Not in V1: color emoji renders through the monochrome glyph path and COLR/CPAL tables are ignored. _resolved; ADR-006 item 6 already decides against color emoji_
- **design/text.md#2** — V1 loads static instances only; no axis animation. _DEFERRED; No design-token variable typeface is shipped yet_
- **design/text.md#3** — Not in V1: greedy wrapping only; no justification or hyphenation. _resolved; ADR-006 item 6_
- **design/text.md#4** — Vertical writing modes are parsed and reported as unsupported for layout; no vertical line boxes in V1. _resolved; text.md §3 + layout.md_
- ***design/text.md#5** — Ship ICU with reduced, statically linked data (locale + break-iteration data built at configure time); no runtime language packs. _resolved; G-16/Q-15 in app-completeness-gap-resolutions-v1.md; ADR-012_ **Implemented (option OFF by default):** `third_party/icu` pins the icu4c-76.1 source tarball and builds static `tessera_icu_common` + `tessera_icu_i18n`; `reduced_data.cmake` trims `icudt76l.dat` to the documented locale set (17,293,904 B / 447 items / 22 bundles, 54.3 %) and emits `locales.json` + `icu_locale_manifest.h`; `ui/text/icu_runtime.*` installs the blob with `udata_setCommonData` (pinned-version assert, root-bundle probe, no shared ICU loaded - asserted in-process), `ui/text/text_breaks.*` provides one UAX #29/#14 break API over UTF-8 UText with the builtin rules kept as the ICU-free backend, and `ui/text/locale_resolver.*` validates locales against the manifest with `icu.locale.fallback`/`icu.locale.missing` diagnostics. Measured cost and the pkgdata deviation are in docs/design/icu-data.md. Tests `icu_locale_pack`, `text_breaks_parity`, `locale_resolver`. Next: make the whole greedy wrap consume UAX #14 and re-baseline the wrap fixtures.
- **design/text.md#6** — RGBA8 coverage atlas with raster glyphs and 4x MSAA-friendly sampling; no SDF in V1. _resolved; D6 decision + text.md §5 + rendering-production-plan_

**[`docs/design/antialiasing.md`](../../docs/design/antialiasing.md#8-open-questions)**

- **design/antialiasing.md#1** — Adopt screen-space `fwidth` edge width in the batched2d SDF shader instead of the fixed local radius; golden mode keeps `aa_radius=0`, so goldens stay bit-exact. _resolved; antialiasing.md §5: keeps ~1 px edges across 0.5x-2x and rotation; ADR-009 golden mode already zeroes AA._
- **design/antialiasing.md#2** — Already decided: 4x MSAA is the only multisample path (opt-in per target, not default); no 8x, FXAA, TAA, or post-process AA in V1. _resolved; rendering-production-plan.md D5; antialiasing.md §2.1's landed 4x path is validation-clean and opt-in._
- **design/antialiasing.md#3** — Grayscale atlas coverage only: `textAa=grayscale`, no subpixel AA or subpixel positioning; coverage blends in the sRGB-encoded 8-bit space. _resolved; D6 coverage text + D2 sRGB-encoded formats; text.md keeps subpixel positioning out of golden mode._
- **design/antialiasing.md#4** — ThorVG rasterizes path AA behind `PathRasterizer` (D1, `TESSERA_ENABLE_THORVG` default OFF); parity is one golden corpus spanning path, SDF and text edges. _resolved; ADR-004 + D1 (ThorVG first, Skia fallback only); parity must be measured, not assumed._
- **design/antialiasing.md#5** — Presets only (`aaMode`, `aaRadius`, `msaaSamples` per §3), never a raw per-primitive radius; golden mode pins them and a power policy may pick a cheaper preset. _resolved; antialiasing.md §3 presets + ADR-019 quality ladder; runtime-config-v1 owns values, not per-node knobs._
- **design/antialiasing.md#6** — CPU goldens are bit-exact (tolerance 0); lavapipe AA goldens are bit-exact where deterministic, else 1 LSB/0.1% and only on GPU-smoke tests. _resolved; ADR-009: software path is bit-exact, GPU runs are perceptual smoke; antialiasing.md §2.2 keeps 1-LSB/0.1% for GPU text._

**[`docs/specs/shader-manifest-v1.md`](../../docs/specs/shader-manifest-v1.md#8-open-questions)**

- **specs/shader-manifest-v1.md#1** — Keep two sources (GLSL to SPIR-V, WGSL) for V1. Trigger: the Big Step D Slang/Tint/naga spike shows parity, build-time and debuggability wins, recorded in a superseding ADR. _DEFERRED; ADR-011 keeps GLSL plus WGSL duplication for V1 and schedules the single-source decision inside Big Step D._
- ***specs/shader-manifest-v1.md#2** — Not in V1: validation rejects any manifest whose stages include compute until a core compute consumer exists; the stage value stays reserved in the schema. _resolved; No V1 pipeline uses compute and manifests are build-time validated (section 5); rejecting early beats silently accepting an untested path._ **Amended 2026-11-24:** a compute stage is accepted alone, because the GPU path rasterizer is the core consumer ([ADR-071](../ADR-071-gpu-compute-tile-rasterizer.md)); combined with a graphics stage it is still `ComputeStageUnsupported`. **Implemented:** `tessera_schema` loader/validator (`include/tessera/schema/manifest.hpp`, `src/schema/src/shader_manifest*.cpp`): strict §1–§3 shape, closed key sets, the §4 rules including `ComputeStageUnsupported`, `std::expected<Manifest, ValidationError>` with 24 stable codes and JSON paths, 1 MiB / depth-32 / count caps (spec §9); tests `manifest_parse`/`manifest_limits`/`manifest_keys`/`manifest_stages`/`manifest_errors`; the authored manifest (`tools/shaders/manifest.json`) is checked by `tools/shaders/manifest_check.cpp` before every `glslc` rule (spec §5).
- **specs/shader-manifest-v1.md#3** — Reflection happens at build time in the WGSL toolchain (naga/Tint) and is checked against the manifest; the browser runtime never reflects WGSL. _resolved; Section 7 already compiles and validates WGSL then checks reflection versus the manifest, and no runtime shader compilation is allowed (ADR-028)._
- **specs/shader-manifest-v1.md#4** — One variant per pipeline in V1; quality and power adaptation use renderScale and optional-effect toggles, not shader variants. Trigger: measured shader cost forces a variant. _DEFERRED; performance.md section 6 adapts effects and renderScale, and ADR-011 keeps a small shader set with one golden per language pair._

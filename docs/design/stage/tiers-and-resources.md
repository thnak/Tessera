# Stage: tiers and resources

Part of the [Stage system design](README.md) (sections 6 and 7).

## 6. Tiers

### 6.1 The table (design targets)

| | Tier 0 poster | Tier 1 low | Tier 2 standard | Tier 3 high |
|---|---|---|---|---|
| Output | poster image or CPU projection, plus text alternative | GPU render | GPU render | GPU render |
| Triangles submitted per frame, after culling | CPU projection up to 2,000 | 100,000 | 500,000 | 2,000,000 |
| Draw calls per frame | 0 GPU (2D draws only) | 64 | 256 | 1,024 (instancing counts as one) |
| Texture side, textures live | n/a | 1024, 16 | 2048, 32 | 4096, 64 |
| GPU memory for the Stage (geometry, textures, targets) | 0 | 48 MiB | 128 MiB | 256 MiB |
| MSAA | none | none | 4x up to a 2048 target | 4x up to a 2048 target, FXAA beyond |
| Lights | none (flat) | 1 directional, hemisphere, 2 point | 8 | 128 clustered, shadow-casting 1 directional (2 cascades) and 2 spot |
| Shadows | none | none | none | shadow maps 2048 |
| IBL | none | hemisphere | diffuse average (L2 harmonics) | prefiltered diffuse and specular |
| Post | none | none | tonemap in material | tonemap, bloom, vignette, FXAA |
| Frame cap while clock driven | on interaction only | 30 | 60 | display rate (capped by the window cap) |
| Required RHI capabilities | none | depth attachment, indexed draw | + instanced indexed draw, depth with MSAA 4x | + sampled depth, half-float color target, cube maps; compute for clustering (optional) |
| Reference GPU time per frame (**target**) | n/a (CPU 1 ms) | 8 ms on an integrated GPU | 8 ms on a mid GPU | 8 ms on a high GPU |

Per-Stage limits above are also the **tier budgets** the validator checks: a scene over a tier's triangle or draw budget is
not rejected, it is **simplified at run time** (below) and a diagnostic names the first limit exceeded.

### 6.2 How a tier is chosen

The choice is a pure function `choose_tier(caps, declared, pressure)` over the ADR-119 registry snapshot
([platform-caps-v1](../../specs/platform-caps-v1.md)), computed at mount and on device or window-monitor change, never in the
frame path:

| Registry fact | Effect |
|---|---|
| GPU class none or software | Tier 0 |
| virtual | cap Tier 1 |
| integrated | Tier 1; Tier 2 when memory class is mid or high and the device reports the Tier 2 capabilities |
| discrete | Tier 3 when the Tier 3 capabilities are present, else 2 |
| memory class low | cap Tier 1 |
| device capability flags (`Draw3dCapabilities` and the Stage extension) | a tier needs all of its capabilities; the capability, never the backend name, is the authority |
| memory pressure level high | demote one tier and release caches ([memory-pressure.md](../memory-pressure.md)) |
| platform Wasm (WebGPU) | cap Tier 2 until the preview budget is re-measured |
| power saver state ([ADR-019](../../../decisions/ADR-019-power-aware-runtime.md)) | frame cap halves; tier unchanged |
| `TESSERA_FORCE_PORTABLE` | no effect on tier (it is about CPU kernels); tests force a tier with an injected value |

The result is clamped into the author's range. If the best available tier is below `minTier` the Stage shows **Tier 0** and
fires `onTierUnmet` (once per mount). The function and its table are unit tested with `ScopedPlatformCaps` (a fake can narrow
and never widen what runs, per ADR-119).

**Declaring a tier.** Apps: `<Stage minTier={1} maxTier={3} preferredTier={2}>` (integers or the names `"poster"`, `"low"`,
`"standard"`, `"high"`, checked at compile time). A generative UI author writes the same props; the host grant caps `maxTier` and
the budgets, and a source that asks for more is clamped with a diagnostic (the model never learns the device). Tier-specific
content uses `<TierGate min max>` around elements; it is part of the scene description and visible to the sandbox validator.

**Deterministic fallback.** Same inputs always choose the same tier. The fallback order is fixed: requested tier, the next lower
supported tier, ..., Tier 0. A load or budget failure at tier N retries at N-1 once with reduced budgets before Tier 0.

### 6.3 Same source, equivalent result

Tier-independent (must be identical or within float tolerance on every tier): object set and hierarchy, transforms after
the fixed-step update, visibility, camera matrices, picking results (CPU, on the same scene data), bounding boxes, accessible
tree, event payloads. Tier-degradable (allowed to differ, in a declared order): MSAA, shadows, IBL, post, texture size, light
count, frame cap, geometry LOD steps. The degradations are monotone: a higher tier never loses a feature a lower one has.
Light reduction at tier limit is by a deterministic importance order (intensity over squared distance to the camera target,
ties by handle), so two runs drop the same lights. Equivalence is tested in section 14.

### 6.4 Tier 0 in detail

Tier 0 is a real tier with its own path, not an error screen. It shows, in order of preference: the **poster** (an image asset
shipped with the app or generated by the build with the lavapipe golden pipeline; drawn as a normal 2D image node whose `alt` is
the Stage's text alternative); else a **CPU projection** of the scene (flat shaded or wireframe triangles, painter's order sorted
by view depth, drawn with the 2D path renderer; supports the same camera so orbit still works, limited to 2,000 triangles and a
1 ms budget); else a **labelled placeholder** box showing the alt text. Picking, controls and events work at Tier 0 because they run on
the CPU scene. The CPU projection keeps zero GPU memory and is what headless runs and software-GPU machines see by default. Implemented in
`render_tier0` (`include/tessera/stage/tier0.hpp`); how it rasterizes and what is not done are in
[delivery.md 15.1](delivery.md#151-status-of-the-implementation).

### 6.5 Run-time simplification

Before the tier changes, a scene over a budget is reduced in a fixed order: texture mip bias (drop the top mip, then another),
shadow resolution, MSAA off, post chain shortened, light count, geometry LOD, and last triangle-count budgeting by culling the
smallest projected objects (never random). Each step is a counter and is reverted with hysteresis when frame time recovers. After
sustained over-budget time (**target**: 60 frames over 1.5 times the cap interval) the tier demotes by one.

## 7. Resources

### 7.1 Caches

Three content-hash-keyed caches live in the renderer and are shared by all Stages on the device:

| Cache | Key | Value | Notes |
|---|---|---|---|
| geometry | hash of vertex and index bytes and layout | vertex buffer, index buffer, bounds, optional position copy for triangle picking | primitive geometries are generated deterministically from their parameters and keyed by them; reference counted per Stage |
| texture | hash of decoded source bytes plus sampling and color-space options | texture with mip chain, size, bytes | halved at load when over the tier's side limit |
| material | hash of the material record | row in the material storage buffer | rows are recycled, the buffer grows in blocks |

Plus a **pipeline cache** keyed by the pipeline state (permutation, depth, cull, blend, sample count, target format), bounded in
count, created at mount for the permutations the Stage uses and not during frames.

### 7.2 Budgets and accounting

Every Stage has a byte budget (from its tier, lowered by the grant) and the renderer has a global budget (a fraction of the
device's reported heap budget, [heap_budget.hpp](../../../include/tessera/rendering/rhi/heap_budget.hpp), RHI 1.23). All GPU
objects are charged to the existing RHI memory categories (`Model3D` from ADR-099 for geometry and textures, the render-target
category for targets), and a finer **Stage ledger** is kept in diagnostics: geometry, texture, target, shadow, post, staging,
instance data. No new RHI enum is needed for accounting. A request over budget is refused with a typed error; before refusing,
the order of section 6.5 applies. A shared cache entry is charged once and attributed to every Stage that references it in the
ledger (reported as shared bytes).

### 7.3 Streaming and eviction

- **Loading is asynchronous.** Asset bytes arrive through the asset bundle or the networking module under the host grant, then
  parsing, validation and image decoding run as tasks on the async runtime ([async.md](../async.md)) with a cancellation token owned
  by the Stage's task scope, never on the UI thread, results as `std::expected`. Upload runs on the UI thread in slices bounded by
  a bytes-per-frame budget (**target** 4 MiB) and a time budget (**target** 1 ms), so a large model does not stall a frame.
- **Placeholders.** A `Model` that is loading renders its bounds as a faint box at Tier 1 and above (none at Tier 0) and
  raises `onLoad` or `onError` once.
- **Eviction.** Unreferenced cache entries stay for a grace period of N frames (so a toggled element does not reload), then are
  freed least recently used first when the budget is hit. A dormant Stage drops its targets and its unshared GPU objects,
  keeps source bytes and CPU scene state, and reloads on wake through the same async path (the ADR-099 loss-recovery rule).
- **Device loss** recreates GPU objects from the CPU scene and the source bytes after `recover()`; scene state, camera and
  handles survive.
- **Texture streaming** (mip-level residency by projected size) is later; V1 loads full chains within the side limit.

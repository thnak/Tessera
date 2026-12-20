# Renderer and RHI design (Big Step B1)

Status: B1 (renderer core, first phase of [Big Step B](../../AGENTS.md#big-steps-group-work-dont-micro-step)) implemented; this file remains the B1 acceptance record. Later slices have landed: B2 layout, text shaping/glyph atlas, dirty rendering and pixel goldens, and B3 window/swapchain on Windows/X11. The current state is the status table in [`docs/README.md`](../README.md#8-status); the detailed GPU contract is [`gpu/README.md`](gpu/README.md).

Detailed GPU contract: [`gpu/README.md`](gpu/README.md) (RHI, frames/sync, resources, pipelines,
backends, GPU tests). This file remains the B1 summary/acceptance record.

See also: [`game-loop.md`](game-loop.md), [`dirty-rendering.md`](dirty-rendering.md),
[`input.md`](input.md), [`window-resize.md`](window-resize.md), [`async.md`](async.md),
[`diagnostics.md`](diagnostics.md), [`resources.md`](resources.md),
[`threading-and-memory.md`](threading-and-memory.md), [`layout.md`](layout.md),
[`text.md`](text.md), [`antialiasing.md`](antialiasing.md),
[`stylesheet-v1.md`](../specs/stylesheet-v1.md), [`runtime-config-v1.md`](../specs/runtime-config-v1.md),
and [`custom-elements-v1.md`](../specs/custom-elements-v1.md).

## Layers

| Layer | Location |
|---|---|
| Scene graph / events | `include/tessera/ui/scene/`, `src/ui/scene/` |
| Batched 2D renderer | `include/tessera/rendering/gpu/`, `src/rendering/gpu/` |
| Custom elements | `include/tessera/element/`, `src/element/` (planned) |
| Thin RHI | `include/tessera/rendering/rhi/` |
| Null backend | `src/rendering/null/` |
| Vulkan backend | `src/rendering/backend/vulkan/` |
| WebGPU backend | `src/rendering/backend/webgpu/` (Big Step D) |
| Demo | `tools/poc/batched2d/` |

The UI layer never includes Vulkan, volk, VMA, or WebGPU headers. The only GPU seam (the RHI, render hardware interface; see [glossary](../reference/glossary.md)) is
`rhi::Device` / `rhi::CommandList`. Custom elements use that same RHI seam; they do not get raw
backend handles.

## RHI surface

- Opaque resources: `Buffer`, `Texture`, `Pipeline`, `RenderTarget`, `CommandList`, `Device`.
- Descriptors: `BufferDesc`, `TextureDesc`, `PipelineDesc`, `RenderTargetDesc`.
- `CommandList` is explicit: begin/end render pass, bind pipeline/vertex buffer/texture,
  viewport/scissor, push constants, draw, copy target to buffer, submit.
- B1 command lists are synchronous one-shot submissions; the backend owns the fence wait.
- No hidden global state and no implicit barriers. The batched renderer owns batch and clip
  policy; the backend owns image-layout transitions for its own targets/textures.
- Lifetime rule: all resources must be destroyed before their `Device`. The demo declares the
  device first so reverse destruction is correct.

## Batched 2D renderer

`gpu::Vertex2D` is 64 bytes:

| Field | Format |
|---|---|
| position | `R32G32_SFLOAT` |
| uv | `R32G32_SFLOAT` |
| color | `R8G8B8A8_UNORM` |
| local | `R32G32_SFLOAT` |
| half_size | `R32G32_SFLOAT` |
| radius | `R32_SFLOAT` |
| mode | `R32_SFLOAT` |
| carve | `R32G32B32A32_SFLOAT` |
| texture_index | `R32_UINT` |

Modes: `0` solid, `1` SDF rounded rectangle, `2` textured quad.

Rules:

- **Batching key:** `(scissor, texture)`. Consecutive quads with the same key share one draw.
  Painter's order is preserved; there is no depth buffer.
- **Clip stack:** axis-aligned scissor rectangles (GPU clip rectangles), intersected on push. Rounded/path clips are B2 or later (no specific release assigned).
- **Transform stack:** 2D affine matrices. Positions are transformed on the CPU, so transforms do
  not break batching. Local coordinates stay in the rectangle's space so the SDF rotates/scales
  with the quad.
- **SDF rounded rects:** (SDF = signed distance field) fragment shader evaluates a rounded-box signed distance. AA (anti-aliasing, see [`antialiasing.md`](antialiasing.md)) radius is
  1 px normally; `--golden` sets it to 0 for hard, pixel-stable edges.
- **Textures:** one combined image sampler per texture; solid/SDF quads bind a 1x1 white texture.
  The B2 glyph atlas (text rendering, see [`text.md`](text.md)) is planned to reuse the same path.
  On a device with descriptor indexing the frame's textures are one array instead, so a texture
  change no longer ends the batch (see below).
- **No `discard`:** transparent SDF fragments write alpha 0 and vanish through alpha blending.
  This avoids a dependency on `shaderDemoteToHelperInvocation`.

### Texture arrays (RHI 1.7, issue #480 part 2)

The batch key above makes a texture change end the batch, so images and glyph-atlas pages
interleaved with text cost one draw call per switch. Measured on a 24-row dashboard (image,
caption, image, body line per row) through the production paint path, **143 of 144 draw calls were
texture switches** - the issue's 19-draw-call reference scene is the exception, not the rule.

`Device::texture_array_capacity()` is the only authority on whether a device can avoid that. When it
is non-zero (Vulkan with `runtimeDescriptorArray` and the sampled-image indexing features; 32 slots,
the length every Vulkan 1.2 implementation must support), the renderer binds the frame's textures as
one array and each vertex carries its slot:

| Path | Draw calls, interleaved dashboard | Pixels |
|---|---|---|
| one set per texture | 144 | baseline |
| texture array | 1 | byte-identical |

The pixels are identical because the array only changes how the same texels are addressed, never
which ones; `tests/gpu/batched2d/texture_array_gpu_tests.cpp` asserts both the draw-call collapse and
the byte identity on a real device.

Two details are load-bearing:

- **The array is bound once per flush, not per batch.** A descriptor set is read when the GPU
  executes the draw, not when it is recorded, so rewriting one set per batch makes every draw read
  the last write. The first implementation did exactly that and the pixel comparison caught it.
- **The frame's array is bounded by the device's capacity.** A frame that draws more distinct
  textures than the array holds keeps the one-set path for the rest, which is the documented bounded
  behavior: the array length is the device's, not the scene's.

A device without the capability keeps the one-set path unchanged, and asking for the array pipeline
or the array bind there is a named error rather than a silent fallback
(`tests/gpu/batched2d/texture_array_fallback_tests.cpp`). WebGPU has no descriptor indexing, so its
WGSL twin always reads the single bound texture and ignores the index.

## Vulkan backend

- Vulkan 1.3 baseline ([ADR-001](../../decisions/ADR-001-vulkan-1-3-baseline.md)) with dynamic rendering (Vulkan 1.3 feature that replaces render-pass objects); no legacy render passes or framebuffers.
- **volk** (Vulkan function loader) loads instance/device entry points dynamically; **VMA** (Vulkan Memory Allocator) owns buffer/image memory.
- One graphics queue and one frame in flight in B1.
- Buffers are host-visible in V1 (first-release scope, see [AGENTS.md rule 8](../../AGENTS.md#non-negotiables)) (vertex, staging, readback). The readback buffer is
  `TRANSFER_DST` with host-random access.
- Textures are `SAMPLED | TRANSFER_DST`, uploaded through a staging buffer, then transitioned to
  `SHADER_READ_ONLY_OPTIMAL`. Each texture owns its sampler and descriptor set.
- Render targets are `COLOR_ATTACHMENT | TRANSFER_SRC`; `R8G8B8A8_UNORM` in B1.
- Frame sequence: transition target to `COLOR_ATTACHMENT_OPTIMAL`, `vkCmdBeginRendering`, draw
  batches, `vkCmdEndRendering`, transition to `TRANSFER_SRC_OPTIMAL`, copy to readback buffer,
  submit, fence-wait, map/read.
- Validation layers are opt-in (`--validation`, debug builds). The demo runs clean.
- Required Vulkan 1.3 features: dynamic rendering. No discard/demote requirement.

## Custom element rendering

- `CustomElement` is a leaf node implemented by a native C++ class; it can record custom
  pipelines, vertex/index buffers, compute, and 3D draws through the RHI.
- **Offscreen** (default): render into a framework-managed color/depth target sized to the node,
  then composite as a texture. Preserves 2D ordering/clipping and supports transparency.
- **Inline** (advanced): record into the current frame target at the node viewport with a depth
  attachment. Opaque/full-bleed only; no 2D children; depth clear/order constraints apply.
- `onDemand` (render only when the element changes) renders on changes; `continuous` animates while visible and pauses when
  hidden/occluded/backgrounded.
- Targets/pipelines are cached; no per-frame pipeline creation; old targets retire after frames
  in flight. No raw backend/OS handles, no runtime shader compilation.
- See [`custom-elements-v1.md`](../specs/custom-elements-v1.md).

## Null backend

Records render-pass, bind, scissor, draw, and vertex counts, plus the active scissor of every draw
(`NullCommandStats::draw_records`). It has no GPU and no image output; it exists so batching,
clipping, transforms, damage scissor containment, and command sequencing can be tested on any
machine.

## Runtime integration (B2/B3)

- **B1:** offscreen target, one frame in flight, full redraw, synchronous submit/wait.
- **B2:** fixed-step loop, dirty style/layout/paint/render, retained draw lists/layers, bounded
  caches, damage rectangles (regions to redraw, see [`dirty-rendering.md`](dirty-rendering.md)) on
  the offscreen path. The scissor-clipped offscreen replay is implemented by
  `Batched2DRenderer::begin_damaged`; present-path damage is still B3.
- **B2:** frame pacing (`maxFps`, vsync modes, dynamic refresh/VRR, render-on-demand; see
  [`game-loop.md`](game-loop.md)) is implemented in the runtime loop (AGENTS.md lists it under B2).
- **B3:** window + swapchain, acquire/present, incremental present/damage where the platform supports it; resize/DPI/lifecycle and
  old-swapchain retirement follow [`window-resize.md`](window-resize.md).
- Async uploads/resource loads arrive through the UI-thread completion queue
  ([`async.md`](async.md)); diagnostics/tracing wrap the frame and GPU passes
  ([`diagnostics.md`](diagnostics.md)).
- Configuration lives in `tessera.json.runtime`; see
  [`runtime-config-v1.md`](../specs/runtime-config-v1.md).
- Deterministic/golden mode always full-redraws into a fixed offscreen target and ignores
  pacing/present settings.

## Demo and reference image

```bash
batched2d_poc --backend vulkan --width 512 --height 512 --out batched2d.png
batched2d_poc --backend null
batched2d_poc --backend null --damage 140,64,160,104
```

`--damage x,y,w,h` is repeatable; it builds a `DamageAccumulator`, prints the redraw plan, and uses
the damaged entry point. With no `--damage` flag the output is unchanged.

Reference: [`docs/images/batched2d.png`](../images/batched2d.png).

`--golden` disables AA. The pixel golden pipeline runs on lavapipe/software (lavapipe = Mesa software Vulkan driver; [ADR-009](../../decisions/ADR-009-deterministic-headless-golden-tests.md), deterministic headless golden tests) and on the CPU canvas; see `tests/gpu/CMakeLists.txt`.

## Known limits

- B1 was offscreen only; the B3 window/swapchain path now exists for Win32 and X11
  (`docs/design/window-resize.md` §0).
- B1 full-redraws; the offscreen `begin_damaged` scissor replay is implemented. Swapchain/present-path
  damage and dirty caches/layers remain later work.
- `Batched2DRenderer` supports `frames_in_flight > 1` and the swapchain path submits over a two-slot
  ring paced by one timeline semaphore (a counter query decides slot reuse; the UI thread never
  waits). See [`gpu/frames.md`](gpu/frames.md) section 5.1.
- `FramePacer` and vsync/present-mode selection exist; the pacer follows a scripted rate change
  (`FramePacer::update`: cap, display refresh and VRR availability, with refresh-divisor cadence).
  Platform display-refresh/VRR queries and present-path damage are pending.
- old engine layout, FreeType/HarfBuzz shaping and the glyph atlas are implemented in B2.
- No vector path rasterizer ([ADR-004](../../decisions/ADR-004-buy-vector-path-rasterization.md), buy vector-path rasterization).
- sRGB formats exist in the RHI and presentation is UNORM (the paint pipeline's output is already
  sRGB-encoded, so an `*_SRGB` surface would double-encode it - issue #791); there is still no
  linear-light/HDR color management policy, and none is scheduled
  (see [ADR-001](../../decisions/ADR-001-vulkan-1-3-baseline.md)).
- No bindless/descriptor indexing on WebGPU (Vulkan has it since RHI 1.7, issue #480 part 2; see
  "Texture arrays" above). WebGPU keeps one descriptor set per texture.
- Goldens from lavapipe/software are wired (dashboard, overlay, text, shapes) plus a CPU solid-rect
  reference.

# ADR-083: Persistent frame target, composited into the swapchain

- Status: **Proposed**, gated on measurement (section 6). Nothing here is implemented; the owner
  decides after the numbers are in.
- Date: 2026-11-30
- Amends: [ADR-018](ADR-018-dirty-rendering-and-frame-pacing.md) (a window's presented frame may be
  a partial redraw), [ADR-020](ADR-020-window-resize-and-lifecycle.md) (the swapchain is a
  presentation resource only).
- Related: [ADR-003](ADR-003-thin-rhi-and-batched-2d-renderer.md) (thin RHI),
  [ADR-049](ADR-049-backend-extensibility.md) (RHI versioning), issues #1253, #1270 and PR #1269
  (oversized MAILBOX swapchain), [dirty-rendering.md](../docs/design/dirty-rendering.md) section 6,
  [performance.md](../docs/design/performance.md) section 6 (adaptive quality),
  [window-resize.md](../docs/design/window-resize.md), [rhi.md](../docs/design/gpu/rhi.md).
- Terms: the **frame target** is a window-owned render target that keeps its pixels from one frame to
  the next. **Composite** is the copy (or present pass) from the frame target into the acquired
  swapchain image. The **direct path** is today's default, which paints into the swapchain image.

## Context

A window frame is painted on one of four paths, chosen per frame by `prepare_paint_target`
(`src/app/window_present_targets.cpp`):

| Path | Paints into | Then |
|---|---|---|
| direct (default) | the acquired swapchain image | present |
| adaptive render scale | a per-slot offscreen target at `renderScale` | filtered blit into the image |
| glass | a per-slot offscreen target at the presented extent (the backdrop copy needs a copy source) | 1:1 blit |
| 4x MSAA | a per-slot multisampled target | resolve, then a present pass |

Every one of them repaints the whole window on every presented frame. Swapchain images keep no
contents between presents, so a caret blink or one changed character costs the same GPU work as a full
relayout. The damage machinery that would avoid this already exists and is tested offscreen
(`begin_damaged`, `LoadOp::Load`, `damage_equivalence_tests`; dirty-rendering.md section 6.4).
It is not used for presented frames: section 6.2 requires "the present path supports damage (or the
target is offscreen)", and the window has neither.

PR #1269 adds a second constraint. On Windows with `VK_KHR_swapchain_maintenance1`, the swapchain
images are larger than the window and shown 1:1 from its top-left corner; that is what removed the
black edge during a live resize. The offscreen paths were written for images exactly the window's
size, so with an oversized swapchain:

- adaptive render scale is turned off, because its blit would stretch the scene over the whole image;
- glass and MSAA allocate image-sized targets and copy the whole image (#1270).

So the frame path has four variants, none of which can redraw only what changed, and one of which is
disabled on the configuration that resizes best.

## Decision (proposed)

**A window paints into one persistent frame target and composites it into the swapchain.**

1. **The swapchain only presents.** Nothing paints into a swapchain image; it receives one composite
   per frame. Swapchain recreation (out of date, a format, present-mode or monitor change, device
   recovery) touches only the swapchain and is decided by its state, as today. The renderer,
   pipelines, text stack and frame target are untouched unless the format changes.
2. **One frame target per window**, sized to the window's physical pixels times the adaptive
   `renderScale`, in the swapchain's format, and usable as a copy source and sampled image. It is
   not per frame slot: every frame is recorded on the one graphics queue, so a pipeline barrier
   orders frame N+1's writes after frame N's composite read without a CPU wait (ADR-021 holds).
3. **Partial redraw on presented frames.** Frame N+1 starts with `LoadOp::Load` and replays only
   the redraw plan's regions (`begin_damaged`). The existing fallbacks are unchanged: a full redraw
   on a resize, a scale or format change, a cap overflow, unsafe damage (translucent overlap,
   backdrop blur, a shadow across the boundary), and the first frame after recreation or recovery.
4. **The composite is always the whole window region.** The swapchain image's previous contents are
   not trusted, so the copy covers the window-sized region (scaled when `renderScale` < 1) and
   lands at the image's top-left corner. That one rule serves exact-size and oversized swapchains
   alike, so adaptive scale works again on the oversized path (#1270). Present-path damage
   (`VK_KHR_incremental_present`, buffer age, DXGI dirty rects) stays a separate, later decision.
5. **The four paths become one.**
   - Adaptive scale is the frame target's size.
   - Glass reads its backdrop from the frame target, which is always a copy source.
   - 4x MSAA makes the frame target multisampled, plus a resolve image. A partial redraw resolves
     only the damaged regions; whether that beats a full-target resolve is measured (section 6).
   - The direct path is retired once the gate in section 6 passes. Until then it stays the default,
     and the persistent target is opt-in (see the follow-up).
6. **Resize updates extents and layout.** A window that changes size reallocates the frame target
   only when it outgrows it. The target keeps the same headroom rule as the oversized swapchain
   (`oversized_axis`), and the scene paints the window-sized region. A live drag therefore
   allocates nothing inside the headroom.
7. **RHI.** A region-to-region copy between targets with different extents is the one likely
   addition: today `blit_target` copies whole targets. It lands as an additive minor version with
   a conformance case (ADR-049); the null backend records it, so the composite is testable without a
   GPU.

"GUI at native resolution, scene at a lower one" (the game-engine split) is **not** part of this
decision. Every Tessera pixel is UI, and text must not be resampled. Heavy content that should render
below native resolution (a canvas, video, a 3D viewport) already has a home in offscreen layers, so
per-layer scale is a follow-up on that seam, not on the frame target.

## Consequences

Expected gains, all to be measured before acceptance:

- A caret blink, a hover or typing redraws a few small regions instead of the whole window: less GPU
  time per frame, and less power on an idle-but-blinking window.
- One frame path instead of four; adaptive scale, glass and MSAA work the same on exact-size and
  oversized swapchains, and #1270 is closed by construction.
- Glass no longer forces an offscreen detour; it is the normal path.

Costs:

- **One extra full-window copy per presented frame.** Arithmetic only, not measured: a 2560x1440
  RGBA8 window is 14.7 MB, about 29 MB of traffic per composite, or about 1.8 GB/s at 60 fps. That is
  under 1% of an RTX 4060's 272 GB/s, but a few percent of a laptop iGPU's shared memory bandwidth.
  Full-redraw scenes (scrolling, animation) get slower by that copy; only partial scenes gain.
- **VRAM:** one more window-sized target, plus headroom; with 4x MSAA, the multisampled target
  persists.
- **Correctness surface:** a persistent target makes stale pixels possible where today they cannot
  happen. The dirty == full contract (`damage_equivalence_tests`) must cover the presented path, and
  every full-redraw trigger in point 3 needs a test.
- **Latency:** none expected. The composite is in the same submission as the paint.

## Alternatives

- **Keep the direct path and add present-path damage** (`VK_KHR_incremental_present` with buffer
  age). This saves the copy, but it needs the swapchain's own images to keep their contents, which
  is not guaranteed (DWM flip model, MAILBOX, recreation). It also does nothing for #1270.
- **Fix #1270 only** (window-sized offscreen targets, region blits). It is the smaller change and keeps
  four paths, but it brings no partial redraw.
- **Per-slot frame targets (one per frame in flight).** Each slot has stale contents from two frames
  ago, so damage would have to be accumulated across frames, and the VRAM is doubled. One target and
  a barrier are enough on a single queue.
- **Do nothing.** The UI is correct today; the cost is GPU time and power on small changes.

## 6. Measurement gate

The decision is accepted only on measured numbers, collected with the persistent target behind an
opt-in switch so both paths run from one build.

| Scene | What it stresses |
|---|---|
| idle window with a blinking caret | the partial best case: one tiny region per blink |
| typing in Notes | small regions, text shaping |
| `tools/bench/tessera/list1000` scroll | full redraw every frame: the copy is pure cost |
| `tools/bench/tessera/hello` rotate | one moving region over a static page |
| live-resize drag (manual) | allocation and full redraws during a drag |
| glass and 4x MSAA variants of the above | the merged paths |

Machines: the RTX 4060 desktop, the 4600H + RX 5300M laptop (integrated and discrete), and lavapipe
for correctness only.

Metrics per scene and path: GPU frame time (the existing timestamp pair), CPU frame time, presented
frames, VRAM (`DeviceMemoryStats`), and package or GPU power over a fixed window (60 s idle-blink,
30 s for the others), using the same tool on both paths.

Proposed thresholds, for the owner to change:

- partial scenes: at least 30% less GPU time, with power down measurably;
- full-redraw scenes: at most 5% more GPU time on the desktop, and at most 10% on the laptop iGPU;
- no change in pixels: the equivalence tests are green on both paths, and goldens are unchanged.

## Follow-up (if accepted)

1. A frame target owned by the window, plus the region copy (RHI minor version, conformance case,
   null recording), behind a runtime switch with the direct path as default.
2. Partial redraw on presented frames, with the equivalence tests extended to the window path.
3. Fold adaptive scale, glass and MSAA into the frame target; close #1270.
4. Run the measurement gate and record the numbers in performance.md.
5. Make the persistent target the default and remove the direct path, or record why not.

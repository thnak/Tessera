# ADR-083: Persistent frame target, composited into the swapchain

- Status: Superseded
- Date: 2026-11-30
- Area: rendering
- Issues: #1253, #1269, #1270
- Amends: ADR-018, ADR-020
- Superseded-by: ADR-146
- Evidence: Superseded by ADR-146: the persistent frame target becomes a frame-graph resource and its hybrid/damage-only/resize rules become graph configurations ([frame-graph.md](../docs/design/gpu/frame-graph.md)); the previous implementation was [frame_target.cpp](../src/app/frame_target.cpp) and `runtime.frameTarget` (`hybrid` default, direct-path `off` switch), measurements in [performance.md](../docs/design/performance.md).
- Related: [ADR-003](ADR-003-thin-rhi-and-batched-2d-renderer.md) (thin RHI),
  [ADR-049](ADR-049-backend-extensibility.md) (RHI versioning), issues #1253, #1270 and PR #1269
  (oversized MAILBOX swapchain), [dirty-rendering.md](../docs/design/dirty-rendering.md) section 6,
  [performance.md](../docs/design/performance.md) section 6 (adaptive quality),
  [window-resize.md](../docs/design/window-resize.md), [rhi.md](../docs/design/gpu/rhi.md),
  [runtime-config-v1.md](../docs/specs/runtime-config-v1.md) (vsync and `dynamicRefreshRate`).
- Terms: the **frame target** is a window-owned render target that keeps its pixels from one frame to
  the next. **Composite** is the copy from the frame target into the acquired swapchain image. The
  **direct path** paints into the swapchain image, as every window does by default today. The
  **image age** of a swapchain image is the number of frames since this window last wrote it.
- History: **Proposed**, gated on measurement (see [Measurement gate](#measurement-gate)). Nothing here is implemented; the owner decides after the numbers are in.

## Context

A window frame is painted on one of four paths, chosen per frame by `prepare_paint_target`
(`src/app/window_present_targets.cpp`):

| Path | Paints into | Then |
|---|---|---|
| direct (default) | the acquired swapchain image | present |
| adaptive render scale | a per-slot offscreen target at `renderScale` | filtered blit into the image |
| glass | a per-slot offscreen target at the presented extent (the backdrop copy needs a copy source) | 1:1 blit |
| 4x MSAA | a per-slot multisampled target | resolve, then a present pass |

Every one of them repaints the whole window on every presented frame. The swapchain image's previous
contents are discarded, so a caret blink or one changed character costs the same GPU work as a full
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

### Prior art

Mature toolkits split into two camps. The ones that keep pixels between frames do it in one of three
ways; the summary below is from their public sources and design notes, not from measurements here.

| Toolkit | Keeps pixels? | How |
|---|---|---|
| GTK 4 (Vulkan) | yes | paints into the swapchain image, keeps a damage region per swapchain image, redraws what that image missed and reports the damage with `VK_KHR_incremental_present` |
| Chromium | yes | page content lives in persistent raster tiles; the compositor draws the damaged rectangle into the back buffer; on Windows the dirty rectangle goes to DXGI `Present1` through DirectComposition |
| Firefox WebRender | yes | picture-cache tiles; where available the OS compositor (DirectComposition, Core Animation) composites the tile surfaces |
| Qt Widgets | yes | a persistent backing store; only the dirty region is flushed to the window (the closest to this decision) |
| Qt Quick, Flutter desktop, Zed GPUI | no | full redraw on every frame; only caches below the frame (glyph atlases, raster caches). Flutter's partial repaint is mobile-only |
| game engines | no | full redraw; the 3D scene at a reduced scale is upscaled, the UI drawn at native resolution |

Two lessons apply. First, partial redraw on a presented frame is ordinary, and it works with
swapchain images that keep their contents when the toolkit tracks each image's age itself (GTK). The
contents are not formally guaranteed, so every one of them has a full-redraw fallback. Second, the
toolkits that keep a persistent surface (Chromium tiles, Qt's backing store) pay a composite, but
only over the damaged region. A full-window copy on every frame is not what any of them do.

## Decision (proposed)

**A window keeps one persistent frame target. Partial frames paint into it and composite only the
damage into the swapchain; full-redraw frames keep painting directly into the swapchain image.**

1. **The swapchain is a presentation resource.** Swapchain recreation (out of date, a format,
   present-mode or monitor change, device recovery) touches only the swapchain and is decided by its
   state, as today. The renderer, pipelines, text stack and frame target are untouched unless the
   format changes.
2. **One frame target per window**, sized to the window's physical pixels times the adaptive
   `renderScale`, in the swapchain's format, and usable as a copy source and sampled image. It is
   not per frame slot: every frame is recorded on the one graphics queue, so a pipeline barrier
   orders frame N+1's writes after frame N's composite read without a CPU wait (ADR-021 holds). The
   target holds the latest painted frame whether or not that frame was shown: a frame that MAILBOX
   replaces, or one skipped after a failed acquire, still updated the target, and the next frame
   builds on it.
3. **Partial redraw on presented frames.** A partial frame starts with `LoadOp::Load` on the frame
   target and replays only the redraw plan's regions (`begin_damaged`). The existing full-redraw
   triggers are unchanged: a resize, a scale or format change, a cap overflow, unsafe damage
   (translucent overlap, backdrop blur, a shadow across the boundary), and the first frame after
   recreation or recovery. Damage rectangles are in the window region's coordinates, which on an
   oversized target or swapchain is the top-left window-sized region; the fallbacks apply to that
   region.
4. **Hybrid: full-redraw frames do not pay a copy.** When the redraw plan is a full redraw and the
   frame needs no frame target (`renderScale` is 1 and there is no glass), the frame paints directly
   into the swapchain image as today; with 4x MSAA it resolves straight into the image. The frame
   target is then marked stale, and the next partial frame becomes a full redraw into the target.
   Scrolling and animation therefore cost what they cost today, plus one full redraw when they stop.
   This is the planner's first rule; see [Per-frame path selection](#per-frame-path-selection).
5. **The composite copies only what the swapchain image is missing.** The window records, per
   swapchain image index, the frame it last wrote into that image. At composite time the copy covers
   the union of the damage of every frame since then, clipped to the window region, so an image of
   age 3 receives the last three frames' damage. A frame painted directly (point 4) counts as full
   damage for every other image. The full window region is copied instead when the image's age is
   unknown: after swapchain creation or recreation, after device recovery, and on any platform or
   driver where retained contents have not been verified. Retaining contents means the acquired image
   is transitioned from `PRESENT_SRC`, never from `UNDEFINED`. A MAILBOX-dropped image still holds
   what the window wrote, so the bookkeeping stays exact. Present-side damage reporting
   (`VK_KHR_incremental_present`, DXGI dirty rectangles) can later reuse the same union; it is a
   compositor hint and a separate decision.
6. **The four paths become one.**
   - Adaptive scale is the frame target's size; the composite is a filtered, scaled copy of the
     damage, rounded out to whole destination pixels. Scale changes are full redraws.
   - Glass reads its backdrop from the frame target, which is always a copy source.
   - 4x MSAA makes the frame target multisampled, plus a single-sample resolve image that is the
     composite source. A partial frame resolves only the damaged regions; whether that beats a
     full-target resolve is measured.
   - The direct path survives only as the full-redraw mode of point 4. Until the gate passes it stays
     the default for every frame, and the frame target is opt-in (see the follow-up).
7. **Resize updates extents and layout.** A window that changes size reallocates the frame target
   only when it outgrows it. The target keeps the same headroom rule as the oversized swapchain
   (`oversized_axis`), and the scene paints the window-sized region. A live drag therefore
   allocates nothing inside the headroom.
8. **RHI.** A region-to-region copy between targets with different extents, optionally scaled, is
   the one likely addition: today `blit_target` copies whole targets. It lands as an additive minor
   version with a conformance case (ADR-049); the null backend records it, so the composite and the
   per-image bookkeeping are testable without a GPU.
9. **Present mode is unchanged.** This decision does not choose a present mode; the composite is in
   the same submission as the paint. See [Present mode and VRR](#present-mode-and-vrr).

"GUI at native resolution, scene at a lower one" (the game-engine split) is **not** part of this
decision. Every Tessera pixel is UI, and text must not be resampled. Heavy content that should render
below native resolution (a canvas, video, a 3D viewport) already has a home in offscreen layers, so
per-layer scale is a follow-up on that seam, not on the frame target.

## Per-frame path selection

One algorithm does not serve every frame: a caret blink, a 4K scroll, a glass panel and a scaled
frame on a weak iGPU each have a different best path. The window therefore runs a small **frame
path planner** instead of one fixed path. It decides at three rates, so most of the decision is not
on the hot path:

| Rate | Inputs | Decides |
|---|---|---|
| per swapchain generation | capabilities: oversized present, retained contents verified, scaled blit, MSAA, compute and storage-image support | which modes exist at all |
| per frame | the redraw plan (damage area and count, full-redraw triggers), glass, `renderScale`, MSAA | direct full redraw, target partial, or target full; damage-only or full composite |
| adaptive, with hysteresis | the GPU timestamp pair per mode, damage ratio over recent frames | thresholds, for example the damage ratio above which a partial frame costs more than a direct full redraw |

Rules that keep it safe:

1. **Every mode produces the same pixels.** The equivalence tests run each mode against the full
   redraw; a mode without that coverage is not selectable.
2. **Switching is not free.** Leaving the direct mode makes the target stale (a full redraw into
   it), so the adaptive thresholds use hysteresis and a minimum dwell of several frames, and a
   switch is counted in the diagnostics.
3. **The decision is cheap and allocation-free:** a few comparisons per frame over values the
   frame pipeline already has. No mode is picked by trial on the hot path; measured costs only move
   thresholds.
4. **Every choice is observable and forceable.** The chosen mode and the reason go to the frame
   diagnostics, and a runtime switch pins any mode, for the gate and for bug reports.

The pattern is not new in this repository: ADR-071 already sends icon-sized paths to the CPU
rasterizer and large ones to the GPU compute rasterizer. The planner applies the same idea to the
frame.

### Compute in the frame path

Compute is used where it is the best tool for a case, never as the only path:

| Job | Best default | Where compute wins |
|---|---|---|
| composite (unscaled) | a transfer copy of the damage rectangles | none: a copy is already bandwidth-bound |
| composite (scaled) | a filtered blit or a fragment present pass | a sharper upscale filter than bilinear, if text quality at `renderScale` &lt; 1 needs it (measured) |
| glass backdrop blur | the existing fragment blur | large radii or areas: a separable blur with shared memory reads each texel once per pass (measured per radius) |
| vector paths | per ADR-071 (CPU small, compute large) | unchanged |
| MSAA resolve of damage | the hardware resolve per rectangle | many tiny rectangles: one dispatch over a rectangle list instead of many resolves (measured) |

Two constraints shape this. The RHI's compute reaches storage buffers only (RHI 1.16); writing a
frame target or a blur result from compute needs a storage-image binding, an additive RHI minor
version. And compute never writes a swapchain image: storage usage on swapchain images is not
guaranteed and does not exist for sRGB formats, so compute output always lands in the frame target
or an offscreen layer and reaches the swapchain through the composite.

A fully compute-based frame (a Vello-style renderer for every primitive, with dirty tiles mapping
naturally onto damage) would replace the batched 2D renderer and amend ADR-003. It is outside this
decision and is a separate ADR, opened only if the planner's measurements show the raster path, not
the composite, dominating partial frames.

### Phase-0 evidence (2026-12-01)

Measured before any implementation with `tests/gpu/batched2d/frame_target_measure`. It paints an
app-like page (325 rounded, bordered rectangles; no text, glass or images) into offscreen RGBA8
targets that stand in for the swapchain image, and reads the GPU timestamp pair of each submission
(median of 120 frames). Machine: the 4600H + RX 5300M laptop. The dGPU numbers are pessimistic,
because the laptop's 4K panel loads the dGPU. GPU milliseconds:

| Frame | 1080p dGPU | 1080p iGPU | 1440p dGPU | 1440p iGPU | 4K dGPU | 4K iGPU |
|---|---|---|---|---|---|---|
| full redraw (today) | 0.757 | 0.655 | 1.348 | 1.188 | 3.088 | 2.765 |
| full redraw + full-window copy | 0.910 | 0.957 | 1.608 | 1.676 | 3.625 | 3.894 |
| full-window copy alone | 0.148 | 0.289 | 0.250 | 0.480 | 0.540 | 1.086 |
| scaled blit 0.75 to full | 0.149 | 0.249 | 0.251 | 0.445 | 0.544 | 0.973 |
| caret (2x20) partial + damage copy | 0.030 | 0.012 | 0.030 | 0.013 | 0.031 | 0.012 |
| caret partial + full-window copy | 0.165 | 0.297 | 0.268 | 0.487 | 0.560 | 1.098 |
| typed line (640x28) partial + damage copy | 0.035 | 0.017 | 0.035 | 0.017 | 0.036 | 0.019 |
| 10% panel partial + damage copy | 0.117 | 0.086 | 0.185 | 0.153 | 0.387 | 0.376 |
| 50% partial + damage copy | 0.454 | 0.458 | 0.802 | 0.804 | 1.797 | 1.858 |

What it settles, and what it does not:

- **Partial redraw pays.** A caret blink or a typed line costs 0.01 to 0.04 ms against 0.7 to 3.1 ms
  for the full redraw: 95% to 99% less GPU time, far past the 30% threshold. The damage copy adds
  about 0.01 ms.
- **The full-window copy is not negligible.** It is 20% (dGPU) to 40% (iGPU, 4K) of a full redraw
  of this scene. Always compositing the whole window would turn a caret blink from about 0.01 ms
  into 0.3 to 1.1 ms on the iGPU, and would make every full redraw 20% to 41% slower. The hybrid
  (point 4) and the damage-only composite (point 5) are therefore required, not optional.
- **The redraw policy's 60% area line holds.** A 50% partial plus its copy costs 58% to 69% of a
  full redraw; extrapolated, the break-even sits at about 75% (iGPU) to 85% (dGPU) of the window,
  so `full_redraw_area_ratio = 0.6` errs on the safe side.
- **Not covered yet:** text, glass and images (real scenes cost more per pixel, which favours
  partial redraw further); a real swapchain and DWM; retained swapchain contents (the canary);
  power; VRR (no VRR display on this machine); the RTX 4060 desktop.

### Window-path evidence (2026-12-01)

Measured with `tests/gpu/app_window_frame_target_measure` (follow-up 8), on the real window path with
follow-ups 1 to 3 in place. The tool shows a visible window with an app-like page: 240 rounded,
bordered cards, each with a line of text. It drives four scenes in each `runtime.frameTarget` mode:

- **caret:** a 2x18 caret toggles.
- **typing:** one card's line changes.
- **panel:** a 120x120 panel changes color.
- **full:** the page background changes, so every frame is a full redraw (the list-scroll stand-in).

Each cell is the median GPU timestamp interval of 240 frames (`WindowFrameStats::last_gpu_frame_time_ms`),
with `vsync=0` and adaptive quality off. Machine: the 4600H laptop, iGPU, which drives the panel. GPU
milliseconds:

| Scene | 1920x1080 off | hybrid | always | 3600x2025 off | hybrid | always |
|---|---|---|---|---|---|---|
| caret | 1.629 | 0.039 | 0.037 | 4.504 | 0.040 | 0.040 |
| typing | 1.603 | 0.063 | 0.059 | 4.585 | 0.062 | 0.062 |
| panel | 1.612 | 0.143 | 0.142 | 4.461 | 0.144 | 0.144 |
| full | 1.458 | 1.443 | 1.739 | 4.461 | 4.385 | 4.684 |

On the iGPU the retention canary verified within the first frames. Every partial frame then copied
only its damage. With `vsync=1` at 3600x2025 the result was the same: 0.042 ms for a caret
against 4.299 ms off, with no full repaints.

**The iGPU meets the gate thresholds:**

- Partial scenes cost 91% to 99% less GPU time than the direct path, far past the 30% threshold.
- With the hybrid, a full redraw costs the same as off: -1.0% at 1080p and -1.7% near 4K, inside the
  2% threshold.
- `always` makes a full redraw 5% to 19% slower, which confirms that the hybrid (point 4) is needed.

The frame target adds one window-sized RGBA8 target: 8.3 MB at 1920x1080 and 29.2 MB at 3600x2025.
The canary adds one 64x32 probe target and an 8 KiB readback buffer.

The first runs measured a window that Windows had marked "Not responding" and replaced with its
ghost window, which made partial frames look three times cheaper. The cause was that
`WindowHost::pump_once()` never dispatched Win32 messages: `Win32Window::poll_events` only copied
queued events, and only the idle wait pumped. It now pumps like `X11Window::poll_events`. Only
numbers taken after that fix are recorded here.

**The RX 5300M meets them too, after follow-up 10.** Before it, many dGPU frames did not stay
partial. The dGPU presents across adapters to the panel that the iGPU drives, so its frame slots stay
busy longer, and an attempt that found its slot in flight (`Busy`) or got no image (`Skipped`)
requested a full repaint (`charge_frame_attempt`). That happened in up to 50% of the frames near 4K
and in over 90% with `vsync=1`. Follow-up 10 carries the unpainted plan into the retry instead.
Measured again after it, same tool and settings, RX 5300M (`VK_LOADER_DEVICE_ID_FILTER=0x7340`):

| Scene | 1920x1080 off | hybrid | always | 3600x2025 off | hybrid | always |
|---|---|---|---|---|---|---|
| caret | 0.921 | 0.030 | 0.030 | 3.159 | 0.030 | 0.031 |
| typing | 0.920 | 0.038 | 0.038 | 3.162 | 0.036 | 0.037 |
| panel | 0.921 | 0.059 | 0.059 | 3.163 | 0.059 | 0.059 |
| full | 0.919 | 0.920 | 0.945 | 3.176 | 3.181 | 3.201 |

- Every frame of the three partial scenes stayed partial and copied only its damage (for example
  236 of 236 caret frames near 4K), and the canary verified in every mode.
- Partial scenes cost 94% to 99% less GPU time than the direct path.
- With the hybrid, a full redraw costs +0.1% (1080p) and +0.2% (near 4K) against off; `always`
  costs +2.8% and +0.8%.
- With `vsync=1` at 1080p, every partial-scene frame stayed partial as well (caret 0.047 ms against
  0.935 ms off).

A host caret blink also latched a full repaint (`tick_caret`), which defeated the frame target for a
real text caret; follow-up 11 fixed it.

Still not measured:

- **Power:** neither the laptop nor the RTX 4060 desktop has a package or GPU power counter without
  extra tooling, so power is estimated from GPU busy time: GPU milliseconds per frame times the frame
  rate. A blinking caret at 60 Hz keeps the RX 5300M busy 5.5% of the time on the direct path and
  0.2% with the frame target.
- **VRR:** the display has no VRR.
- **Glass and 4x MSAA:** those frames do not use the frame target yet (follow-up 4).

### RTX 4060 desktop evidence (2026-12-01)

Same tools, same settings, Windows (MSVC Release), NVIDIA driver 32.0.16.2140, Vulkan 1.4.357, run
after PR 1279's fixes. The GPU is much faster than the laptop's, so every figure is small in
absolute terms; the ratios are what carry over. `frame_target_measure`, GPU ms (median of 120):

| Frame | 1080p | 1440p | 4K |
|---|---|---|---|
| full redraw (today) | 0.087 | 0.154 | 0.299 |
| full redraw + full-window copy | 0.107 | 0.188 | 0.376 |
| full-window copy alone | 0.022 | 0.035 | 0.092 |
| partial caret 2x20, damage copy | 0.005 | 0.005 | 0.004 |
| partial typed line, no copy | 0.004 | 0.003 | 0.003 |
| partial 10% panel, no copy | 0.012 | 0.016 | 0.032 |

- A full-window copy adds 22% to 26% to a full redraw, so the hybrid and the damage-only composite
  are needed here as well; the 60% full-redraw area line was not re-derived on this machine.
- A caret frame with its damage copy costs 94% (1080p) to 99% (4K) less than a full redraw.

`app_window_frame_target_measure`, a visible 1920x1152 window with 240 text cards, GPU ms p50
(`off` against `hybrid`):

| Scene | off | hybrid | always |
|---|---|---|---|
| caret | 0.045 | 0.005 | 0.006 |
| typing | 0.045 | 0.005 | 0.006 |
| panel | 0.045 | 0.007 | 0.008 |
| full redraw | 0.045 | 0.045 | 0.076 |

- **Thresholds:** partial scenes use 84% to 89% less GPU time than direct (gate: 30%); a hybrid full
  redraw costs the same as direct (gate: at most 2%). `always` costs 69% more on a full redraw, as
  on the laptop's iGPU, which is why `hybrid` is the proposed default.
- **Retention canary:** it reached Verified on NVIDIA, with 240 damage-only copies in each partial
  scene and the audit probes passing, so the damage-only composite is on this driver.
- The `off` column is the same 0.045 ms in every scene, which suggests the direct path's cost on
  this GPU sits at the timestamp resolution; read the ratios as an upper bound on the saving.
- **Open: `app_window_frame_target` fails on this machine**, deterministically, at its forced
  downgrade step. The adaptive controller does downgrade (step 2, scale 0.875), but the frame is not
  presented through the scaled resample and still goes through the frame target. The likely cause, not yet confirmed
  on this machine: `window_frame.cpp` documents that the adaptive render scale does not apply to an
  oversized swapchain (its resample would stretch the whole image), so the test's expectation
  would hold only where the swapchain is not oversized. Equivalence (`differing_bytes=0`), retention, damage copies
  and validation (0 messages) all pass. Whether adaptive scale should keep working with an
  oversized swapchain is a product decision, not taken here.

## Present mode and VRR

Today the swapchain is FIFO when vsync is on and prefers MAILBOX when it is off. The oversized
swapchain from PR #1269 switches to MAILBOX even with vsync on, because a FIFO queue ghosts and cuts
edges while the window grows. Frames are still paced by the app (`FramePacer`, present on damage),
so MAILBOX adds no idle presents and, at or below the refresh rate, holds at most one queued frame.

VRR (variable refresh rate) is not detected yet: the Windows and X11 displays report `vrr = false`
as an assumption, so `FramePacer` never runs in its VRR mode. Under VRR the display refreshes when a
frame arrives, so for an app that presents below the refresh rate, MAILBOX and FIFO should deliver
the same frames at the same times. Whether a given driver and DWM keep VRR engaged for a windowed
MAILBOX swapchain is not documented reliably, and reports conflict, so it is measured, not assumed
(see the gate). If MAILBOX turns out to disable VRR on a driver, the fix belongs in the swapchain
policy (FIFO outside a live resize, or MAILBOX only during one), not in this decision.

## Live resize and swapchain races

The resize artefacts fixed in PR #1269 are a latency race, not a data race. When the user drags an
edge, DWM shows the new window rectangle at its next composition. The frame laid out for that size
arrives at least one frame later: the size message, then layout, recording, the GPU work, the
present, then the next DWM composition. Until then DWM shows the last presented image at the new
size. An exact-size image leaves the grown strip uncovered (black). A FIFO queue then shows frames
laid out for older sizes (ghosting while growing, a cut edge while shrinking). The oversized MAILBOX
swapchain hides the strip and drops the stale queue. Each direct frame clears the whole image to
the canvas colour, so the strip shows canvas, not black. The one-frame lag itself remains. Removing
it needs the present to land before DWM shows the new rectangle, which means waiting on the
compositor from the UI thread (ADR-021 forbids it); no part of this decision tries to.

This decision must not make that worse, and it adds state that can go stale during a drag:

1. **No added frame of latency.** A size change is a full redraw, so at render scale 1 without
   glass the drag runs on the hybrid's direct mode (point 4), exactly as today. Scaled or glass
   frames add the composite to the same submission, well under a millisecond (see
   [Consequences](#consequences)), never a frame.
2. **The image outside the window region is part of the composite.** Today every frame clears the
   whole oversized image, so pixels beyond the window are always canvas. A damage-only composite
   clipped to the window region would leave a larger, older layout there after a shrink, and the
   next grow would reveal it for a frame: a new glitch. So a window size change resets every
   swapchain image to unknown age. An image of unknown age gets the full window region and has the
   rest of the image cleared to the canvas colour. The damage-only composite only runs on images
   whose last write was at the current window size.
3. **A replaced frame target outlives its readers.** A target that grows past its headroom is
   reallocated, but frames in flight may still composite from the old one. The old target is
   released only when those frames' slots complete, the same deferred rule the vector texture cache
   uses, never by waiting.
4. **Bookkeeping follows the swapchain's outcome.** An `OutOfDate` acquire or present recreates
   the swapchain, and recreation resets every image's age. A `Suboptimal` present was shown, so
   the image keeps the frame it received. A frame skipped because its slot is busy changes neither
   the target nor any image.
5. **One queue keeps it ordered.** The frame target is written and read only by submissions on the
   graphics queue, in recording order, so frames recorded at different sizes during a drag cannot
   interleave. The per-image records are updated on the UI thread when a frame is recorded, in the
   same order.

The fallback without `VK_KHR_swapchain_maintenance1` (exact-size FIFO, the recreation budget) keeps
its uncovered strip. A window-class background or `WM_ERASEBKGND` fill in the canvas colour may turn
that strip from black into canvas. It is cheap but unverified with a Vulkan swapchain, so it is
tracked as a separate follow-up, not part of this decision.

## Consequences

Expected gains, all to be measured before acceptance:

- A caret blink, a hover or typing redraws and composites a few small regions instead of the whole
  window: less GPU time per frame and less power on an idle-but-blinking window.
- Full-redraw scenes keep today's cost (point 4), apart from one full redraw when a burst ends.
- One frame path instead of four; adaptive scale, glass and MSAA work the same on exact-size and
  oversized swapchains, and #1270 is closed by construction.
- Glass no longer forces an offscreen detour; it is the normal path.

Costs:

- **Composite traffic.** The cost is a copy of the damage union, which for small changes is a few
  kilobytes per frame. The full-window copy happens only in the fallbacks of point 5 and on
  scaled or glass frames that are full redraws anyway. For scale, the full-window worst case,
  arithmetic only: a 2560x1440 RGBA8 window is 14.7 MB, about 29 MB of read plus write per
  composite. A full-copy fallback on every caret blink (about two presents a second) is about
  60 MB/s; on every frame at 60 fps it would be about 1.8 GB/s, a few percent of a laptop iGPU's
  shared memory bandwidth, and that case is exactly what points 4 and 5 avoid. Framebuffer
  compression on desktop GPUs may lower the real traffic; only measurement tells.
- **VRAM:** one more window-sized target, plus headroom; with 4x MSAA, the multisampled target and
  its resolve image persist.
- **Correctness surface:** a persistent target and retained swapchain contents make stale pixels
  possible where today they cannot happen. The dirty == full contract (`damage_equivalence_tests`)
  must cover the presented path, including the per-image age bookkeeping, the hybrid transitions and
  every full-redraw trigger in point 3. A debug switch forces the full-window composite, so a
  stale-pixel report can be bisected between the target and the composite.
- **Latency:** none expected. The composite is in the same submission as the paint.

## Alternatives

- **Direct path with per-image damage (the GTK approach).** Paint into the swapchain image, keep a
  damage region per image, and redraw the union since that image's last use. It needs no copy and no
  extra VRAM, and it depends on retained swapchain contents exactly as point 5 does. It does nothing
  for adaptive scale, glass or MSAA, which still need an offscreen target, nor for #1270. With the
  hybrid and the damage-only composite, the frame target costs about one extra copy of the damage
  union over this approach, in exchange for one path for every feature.
- **Fix #1270 only** (window-sized offscreen targets, region blits). It is the smaller change and keeps
  four paths, but it brings no partial redraw.
- **Always composite the whole window** (this ADR's first draft). Simplest and immune to swapchain
  content retention, but it adds a full-window copy to every frame, including full-redraw scenes
  where it is pure cost. It remains the fallback of point 5.
- **Per-slot frame targets (one per frame in flight).** Each slot has stale contents from two frames
  ago, so damage would have to be accumulated across frames, and the VRAM is doubled. One target and
  a barrier are enough on a single queue.
- **Do nothing.** The UI is correct today; the cost is GPU time and power on small changes.

## Measurement gate

The decision is accepted only on measured numbers, collected with the frame target behind an opt-in
switch so every mode runs from one build: direct (today), frame target with full-window composite,
and frame target with the hybrid and damage-only composite.

| Scene | What it stresses |
|---|---|
| idle window with a blinking caret | the partial best case: one tiny region per blink |
| typing in Notes | small regions, text shaping |
| `tools/bench/tessera/list1000` scroll | full redraw every frame: the hybrid should match direct |
| `tools/bench/tessera/hello` rotate | one moving region over a static page |
| live-resize drag (manual) | allocation, full redraws and the composite fallback during a drag; grow after shrink must show no older layout beyond the edge |
| glass and 4x MSAA variants of the above | the merged paths |

Machines: the RTX 4060 desktop, the 4600H + RX 5300M laptop (integrated and discrete), and lavapipe
for correctness only.

Metrics per scene and mode: GPU frame time (the existing timestamp pair), CPU frame time, presented
frames, composite bytes (full versus damage-only), VRAM (`DeviceMemoryStats`), and package or GPU
power over a fixed window (60 s idle-blink, 30 s for the others), using the same tool on every mode.

Platform checks, recorded per machine and driver:

- whether swapchain images keep their contents across present (a canary pattern outside the damage
  must survive), which decides if the damage-only composite is enabled there;
- whether VRR stays engaged with the oversized MAILBOX swapchain and with FIFO, on a VRR display,
  read from the monitor's refresh readout while a scene presents below the maximum rate.

Proposed thresholds, for the owner to change:

- partial scenes: at least 30% less GPU time than direct, with power down measurably;
- full-redraw scenes with the hybrid: at most 2% more GPU time than direct on every machine;
- no change in pixels: the equivalence tests are green in every mode, and goldens are unchanged.

## Follow-up (if accepted)

1. A frame target owned by the window, plus the region copy (RHI minor version, conformance case,
   null recording), behind a runtime switch with the direct path as default. **Landed
   2026-12-01:** `runtime.frameTarget` (off by default), RHI 1.25 `Swapchain::supports_copy_present()`
   with `copy_target_region` into an acquired image, one window-owned target retired on resize
   (`src/app/frame_target.*`), `app_window_frame_target` (validation-clean, RX 5300M and its iGPU).
   Every frame is still a full redraw and copies the whole target.
2. Partial redraw on presented frames with the full-window composite, the equivalence tests extended
   to the window path. **Landed 2026-12-01:** over a valid frame target a partial plan replays its
   regions with `LoadOp::Load` through `ClippedPaintSink`; `app_window_frame_target` reads the
   target back after partial frames and after a full repaint and requires them byte-identical. The
   test found three defects, all fixed: the window's frame pipeline runs at dpi 1, so its plan is
   in CSS pixels and is now mapped to device pixels (rounded out; touching regions fall back to a
   full redraw); a scene without a root background relied on the pass clear, so a partial frame
   now fills its regions with the clear color first (a translucent window keeps the full redraw);
   and `ClippedPaintSink` drew a rounded rect or ring cut by a region as plain rects, filling the
   corners, and now replays it under the region's clip.
3. The hybrid full-redraw mode and the per-image damage-only composite, with the retention canary.
   **Landed 2026-12-01:** `runtime.frameTarget` is now `off` | `hybrid` | `always`. In `hybrid` only
   frames whose plan is partial go through the frame target; a full redraw paints directly and marks
   the target stale. Each swapchain image collects the damage of every frame since it was last
   written (`src/app/composite_damage.*`, at most 16 regions, then whole), and the composite copies
   that list with one RHI 1.25 `copy_target_regions`. The copy is limited to that list only once
   the retention canary (`src/app/retention_canary.*`) is Verified. The canary copies four 16x16
   tiles of an acquired image that no frame changed since its last write, next to the same tiles of
   the target, and reads them back after the frame completes, without a CPU wait. Four probes on two different images
   (or 16 on the only image a present mode hands back) must match. One mismatch means whole-target copies for the window's lifetime. A verified
   canary keeps auditing one probe per 64 composites, which also catches a wrong damage list. It
   needs swapchain images that can be read: RHI 1.25 `SwapchainDesc::present_readback` and
   `Swapchain::supports_present_readback()` (Vulkan `TRANSFER_SRC`, requested only when the frame
   target is on). `app_window_frame_target` sees the canary reach Verified on the RX 5300M and its
   iGPU, with damage-only copies and passing audits, validation-clean. It also checks the hybrid
   sequence: direct full repaint, then a full redraw into the target, then partial frames.
4. Fold adaptive scale, glass and MSAA into the frame target; close #1270.
5. The frame path planner with forced modes and diagnostics; adaptive thresholds only after the
   gate has per-mode timings. Compute jobs (scaled filter, large-radius blur, batched resolve) each
   land behind their own measurement, with a storage-image RHI minor version if one is taken.
6. A unit test on the null backend for the resize rules (a size change resets image ages, the area
   outside the window is cleared, a reallocated target is released only after its readers).
7. VRR detection on Windows and X11, so `FramePacer` and the gate's VRR check have a real signal.
8. Run the measurement gate and record the numbers in performance.md (the phase-0 tool above covers
   the offscreen rows; the window, power and canary rows need the switch from step 1). **Window rows
   measured 2026-12-01** on the 4600H laptop: see
   [Window-path evidence](#window-path-evidence-2026-12-01). The iGPU passes, and the RX 5300M passes
   since follow-up 10. The host caret is partial since follow-up 11. Power (estimated from GPU busy time), VRR
   and the RTX 4060 desktop are still open.
9. Make the frame target the default for partial frames and keep direct painting only as the hybrid
   full-redraw mode, or record why not.
10. Keep the damage across a frame attempt that paints nothing (`Busy`, `Skipped`). **Landed:**
    the window driver calls `AppHost::carry_unpainted(plan)` instead of requesting a full repaint.
    The host keeps up to 16 regions and adds them to the next frame's damage after the tick, so the
    retry's plan covers them merged with its own damage; a full plan, or more regions, latches the
    full repaint. The frame target stays valid. `app_host_repaint` covers the carry, and the hybrid
    check of `app_window_frame_target` no longer needs its retry loop.
11. Damage the host caret instead of latching a full repaint on every blink. **Landed:** with a
    caret target (`WindowOptions::caret_target`), `tick_caret` and `set_caret_active` no longer
    request a full repaint. The published decoration already dirties the field's node, and
    `node_damage_rect` now adds the caret's 2 px reach past the end of a text node that carries a
    decoration, so a blink repaints only that field and a partial frame cannot leave a caret column
    behind. An app that paints the caret itself from `caret_visible()` still gets the full repaint,
    because no plan can place that caret. `caret_blink_target` asserts that neither the
    activation nor a flip is a full repaint; `damage_pass` covers the reach.

### Amendment: a partial plan keeps the full-quality extent (2026-12-07, issue #1457)

A frame at a lowered adaptive render scale renders into a separate offscreen target, so it bypasses
the frame target and leaves it stale; the next frame then has to repaint in full, is slow again,
and keeps the controller down, so under load every frame became a full repaint and `always` and
`hybrid` stopped helping (on lavapipe at 6 or more raster threads: hover latency 31 ms against 13 ms
at 4). A frame whose plan is partial, under `always` or `hybrid`, now keeps the presented extent;
only a frame that redraws everything is scaled. Measured with the fix on `samples/guibench`,
300 rows, `always`: 13 to 15 ms at 4, 6 and 8 raster threads; `hybrid` 13 to 19 ms at 1, 4 and 8
(it was 88 ms at 1). The default is unchanged (`off`).

### Amendment: `hybrid` is the default (2026-12-07)

`runtime.frameTarget` defaults to `hybrid`. `off` had been the default while the repository was
unstable and the direct path was the hot path being traced; `hybrid` only routes frames with a
partial plan through the target, so a full redraw (a scroll, an animation) paints directly and pays no
copy. `off` stays available as the direct-path switch and the baseline of the measurement gate.
Real-GPU numbers for the gate are still to be recorded.


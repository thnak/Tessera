# ADR-146: A frame graph above the RHI replaces the four hand-written frame paths; OS compositor layers for special surfaces

- Status: Accepted
- Date: 2026-12-16
- Area: rendering
- Issues: #1854, #1840, #1850, #1835, #1836, #1302, #1848
- Amends: ADR-003, ADR-018, ADR-020
- Supersedes: ADR-083
- Evidence: Accepted (owner, 2026-12-16, [#1854](https://github.com/thnak/Tessera/issues/1854)); the design is in [`../docs/design/gpu/frame-graph.md`](../docs/design/gpu/frame-graph.md). Landings 1 and 2 are on main: [`frame_graph_types.hpp`](../include/tessera/rendering/frame_graph/frame_graph_types.hpp), [`frame_graph.hpp`](../include/tessera/rendering/frame_graph/frame_graph.hpp), [`compiled_frame_graph.hpp`](../include/tessera/rendering/frame_graph/compiled_frame_graph.hpp), [`frame_graph_plan_cache.hpp`](../include/tessera/rendering/frame_graph/frame_graph_plan_cache.hpp), [`frame_graph_executor.hpp`](../include/tessera/rendering/frame_graph/frame_graph_executor.hpp), [`src/rendering/frame_graph/`](../src/rendering/frame_graph/frame_graph.cpp) (including `render_pass_grouping.cpp`), [`resource_state.hpp`](../include/tessera/rendering/rhi/resource_state.hpp), the `transition_resources` lowering in `src/rendering/*`, and tests `frame_graph_compile`, `frame_graph_order`, `frame_graph_record`, `frame_graph_resources`, `frame_graph_execute`, `frame_graph_grouping`, `frame_graph_vulkan`, `resource_state_null`, `resource_state_vulkan`; landing 3 (the window-path switch: [`window_frame_graph.hpp`](../src/app/window_frame_graph.hpp), [`window_frame_graph.cpp`](../src/app/window_frame_graph.cpp), [`window_frame_passes.cpp`](../src/app/window_frame_passes.cpp), the `self_managed` pass flag, and the removed `window_present_targets.cpp`/`window_paint_target.hpp`) is on main behind the parity gate; landing 4 has started with the #1850 underlay/overlay hooks ([`frame_layer_hook.hpp`](../include/tessera/app/frame_layer_hook.hpp), [`frame_layer_pass.hpp`](../src/app/frame_layer_pass.hpp), the registration in [`window_frame_graph.cpp`](../src/app/window_frame_graph.cpp), tests `app_window_frame_layers` and `app_window_frame_layers_null`), with the remaining feature nodes and measurements in landings 4-6. Landing 5 has started: the platform compositor-layer seam ([`compositor_layer.hpp`](../include/tessera/hal/compositor_layer.hpp), [`manual_compositor.hpp`](../include/tessera/hal/manual_compositor.hpp), [`Platform::compositor()`](../include/tessera/hal/platform.hpp)), the window-owned registry ([`window_layer_registry.hpp`](../src/app/window_layer_registry.hpp), [`window_layers.cpp`](../src/app/window_layers.cpp), [`window_compositor_layers.hpp`](../include/tessera/app/window_compositor_layers.hpp)) and the `compositor_layer` and `window_layer_registry` tests; the Wayland `wl_subsurface` backing ([`window_wayland_compositor.cpp`](../src/platform/linux/window_wayland_compositor.cpp), [`window_wayland_layer.cpp`](../src/platform/linux/window_wayland_layer.cpp), tests `window_wayland_layers`, `window_wayland_layers_fake` and `wayland_layer_plan`) has landed; DirectComposition and the special-surface validation are next.
- Related: [ADR-003](ADR-003-thin-rhi-and-batched-2d-renderer.md) (thin RHI stays thin; amended by
  section 9), [ADR-083](ADR-083-persistent-frame-target.md) (persistent frame target; superseded by
  section 3 and folded into a graph resource), [ADR-018](ADR-018-dirty-rendering-and-frame-pacing.md)
  (damage, idle and flicker-free frames), [ADR-020](ADR-020-window-resize-and-lifecycle.md) (window
  resize and lifecycle, swapchain recreation), [ADR-021](ADR-021-async-runtime.md) (never block the
  UI thread), [ADR-049](ADR-049-backend-extensibility.md) (RHI versioning), [ADR-050](ADR-050/README.md)
  (one device per group), [ADR-084](ADR-084-native-d3d12-backend.md) and
  [ADR-053](ADR-053-native-metal-backend.md) (backends), [ADR-142](ADR-142-process-platform-layer.md)
  (platform owns OS connections, window owns surface), [`rhi.md`](../docs/design/gpu/rhi.md),
  [`frames.md`](../docs/design/gpu/frames.md), [`window-resize.md`](../docs/design/window-resize.md),
  [`dirty-rendering.md`](../docs/design/dirty-rendering.md),
  [`offscreen-layers.md`](../docs/design/gpu/offscreen-layers.md). Tracking:
  [#1840](https://github.com/thnak/Tessera/issues/1840). Order of the structural refactors:
  [AGENTS.md, Implementation priority](../AGENTS.md#implementation-priority) item 3 (platform layer
  #1853, frame graph #1854, then layout #1851).
- Terms: **frame graph** = the pass-and-resource scheduler above the RHI. **Pass** = ordered GPU work
  with declared resource reads and writes (graphics, compute, transfer or present). **Resource** =
  target, texture or buffer a pass reads or writes; **transient** (created and destroyed inside one
  frame), **persistent** (kept across frames, e.g. the frame target or cache) or **imported**
  (owned outside the graph, e.g. a swapchain image or an external texture). **Configuration** = one
  named graph shape (direct/scale/glass/MSAA, partial/full) chosen per frame. **Special surface** =
  content whose pixels are not ordinary UI (video/external texture, `NativeHost`, underlay/overlay).
  **OS layer** = an OS-compositor surface separate from the window's UI target (DirectComposition
  visual, Wayland subsurface, Core Animation layer later). **Parity gate** = section 7.
- History: Accepted (owner, 2026-12-16, issue [#1854](https://github.com/thnak/Tessera/issues/1854));
  the three decisions in section 2 are the owner's, recorded on the issue. Landing 1 (the frame-graph
  model, compiler and plan cache, with null-backend recording tests), landing 2 (abstract
  transition derivation, transient lifetime/pool/aliasing planning, the RHI 1.31
  `ResourceState`/`transition_resources` seam with null/Vulkan/D3D12/WebGPU/Metal lowering and
  conformance tests, and executor-side transition recording with resource bindings and
  render-pass grouping) and landing 3 (the window frame built as a graph configuration with paint and
  compose passes, its hand-written paint-target planner deleted) have landed; landing 4 is under
  way with the #1850 underlay/overlay hooks as graph passes (app-facing registration, declared frame
  target states and transitions, damage-aware with a `wants_frame` redraw request, idle still zero
  presents, and the raw-API escape documented as its follow-up). Section 8's remaining feature nodes and
  measurements are next; the OS compositor seam of section 4 has landed as described above, with the
  Wayland `wl_subsurface` backing landed and DirectComposition still to come. ADR-083's decision is
  folded in and superseded.

## Context

A window frame is painted on one of **four hand-written paths** chosen per frame by
`WindowHost::Impl::prepare_paint_target` (`src/app/window_present_targets.cpp`) and
`render_and_present` (`src/app/window_frame.cpp`):

| Path | Paints into | Then |
|---|---|---|
| direct (default) | the acquired swapchain image | present |
| adaptive render scale | a per-slot offscreen target at `renderScale` | filtered blit into the image |
| glass | an offscreen target at the presented extent (the backdrop copy needs a copy source) | 1:1 blit |
| 4x MSAA | a per-slot multisampled target | resolve and sample into the image |

ADR-083 added a persistent frame target (hybrid/damage-only composite with a retention canary) as a
further branch, and view-transition composition owns its own target and composite. The branches are
mutually exclusive, every presented frame repaints the whole window, and the combinations the
features need are mostly excluded: adaptive scale is disabled on the oversized swapchain that
resizes best, glass + MSAA is documented as unsupported, and the paths only exist in the Vulkan
window driver. [`rhi.md`](../docs/design/gpu/rhi.md) says the RHI is not a render graph and nothing
above it is one either, while [`frames.md`](../docs/design/gpu/frames.md) section 4 says the frame
is "an explicit pass list, not a general render graph". Every new feature therefore multiplies the
hand-written branches:

- underlay/overlay passes sharing the device ([#1850](https://github.com/thnak/Tessera/issues/1850));
- external texture import for video, camera and native surfaces ([#1302](https://github.com/thnak/Tessera/issues/1302));
- a tiled large-frame pyramid ([#1835](https://github.com/thnak/Tessera/issues/1835));
- GPU format conversion and debayer ([#1836](https://github.com/thnak/Tessera/issues/1836));
- Stage 3D, glass, `NodePaintHook` offscreen and `NativeHost` ([#1848](https://github.com/thnak/Tessera/issues/1848)).

This is the same structural gap that grid and table had on top of Yoga
([#1851](https://github.com/thnak/Tessera/issues/1851)): an escape-hatch feature has no first-class
place to declare its work.

## Decision (owner, 2026-12-16, issue #1854)

1. **A full frame graph above the RHI.** Features declare passes and the resources they read and
   write; the graph orders passes, derives layout transitions and barriers, pools and aliases
   transient targets, and schedules async compute. It replaces the four paths; ADR-083's persistent
   frame target becomes a graph resource; the #1850 hooks become graph nodes.
2. **OS compositor for special surfaces.** Video/external surfaces, `NativeHost` and overlays may use
   OS layers (DirectComposition on Windows, Wayland subsurfaces, Core Animation later); ordinary UI
   still renders into one target per window. Tiles of UI content as OS layers are not in scope.
3. **Strategy: replace wholesale behind a parity gate**: merge when every golden is byte-identical,
   idle still means zero presents, and GPU/CPU benchmarks are not slower. No parallel paths on
   `main`.

## Decision text

### 1. The graph is above the RHI; the RHI stays thin

The graph is a new rendering layer between the batched 2D renderer/app frame pipeline and the RHI
(`include/tessera/rendering/frame_graph/`, `src/rendering/frame_graph/`, namespace
`tessera::rendering::frame_graph`). It knows passes, resources, states, lifetimes and queues; it
does **not** know GPU API objects, memory allocation APIs, swapchain handles or OS surfaces. No
public graph header includes Vulkan, D3D12, Dawn, Metal or backend headers.

The RHI remains the only seam to a GPU API (ADR-003). The graph lowers a compiled plan to RHI
commands; the backend still owns API objects, image layouts, memory and native synchronization. The
one additive RHI capability this needs is a defaulted, minor-versioned transition/pass-declaration
seam (abstract resource states such as sampled read, color/depth attachment, transfer source/
destination, storage read/write and present; batched resource-state transitions; compute/graphics
queue edges), allocated as the next free RHI minor per ADR-049 in the landing that adds it. Backends
translate those abstract states to native barriers (`VkImageMemoryBarrier`/dynamic rendering,
`ID3D12Resource::ResourceBarrier`, Metal encoders/hazard tracking, WebGPU usage scopes); the null
backend records every transition, pass, transient lifetime and queue edge deterministically. The
RHI does **not** gain graph types, pass culling, aliasing policy or automatic ordering: those stay
above it. Callers outside the graph keep their existing RHI operations; no second graph-shaped seam
is added to the RHI.

### 2. Graph model and compile rules

A `FrameGraph` is a caller-owned builder with stable `ResourceId`/`PassId` handles and storage
reserved at construction: declaring and compiling a frame does **not** allocate in the steady state
and creates no RHI objects. Resources are transient, persistent or imported, with extent, format,
sample count and usage declared up front. Passes are graphics, compute, transfer or present, declare
every read and write with its state, and carry a record callback/context; present and side-effecting
passes are explicit roots.

Compilation is deterministic and pure:

1. validate declarations and reject conflicting or missing uses with `std::expected` and stable
   error codes (never throw on a frame path);
2. cull passes whose outputs reach no root and that have no side effect;
3. topologically order the rest by read/write dependencies (write→read, read→write, write→write)
   and explicit queue edges, with declaration order as the deterministic tie-break and a cycle
   error;
4. derive each resource's state timeline and the minimal batched transitions and barriers between
   uses, coalescing adjacent transition lists and tracking render-pass load/store and queue
   ownership;
5. group compatible consecutive graphics passes into render passes where a backend requires it;
6. assign transient resources lifetimes and reuse pooled buckets, aliasing overlapping-free
   lifetimes only when the backend reports memory aliasing; the pool is bounded and retained across
   frames like the existing offscreen pool;
7. place compute passes on the compute queue only when the backend reports the capability; a
   conservative legal schedule (everything on the graphics queue in topological order) is always
   available, and async compute lands only with measurements;
8. emit a `CompiledFrameGraph` plan: ordered passes with resolved bindings, transitions,
   transient allocations and queue edges.

A compiled plan is cached by configuration key (extent/format/samples/capabilities/damage class) and
recompiled only when that key changes or the device/swapchain generation changes. Execution records
the plan into an RHI `CommandList`; pass boundaries carry trace spans and GPU timestamps per pass, so
per-pass timings need no separate mechanism. Graph compilation and execution remain separable from
the UI thread so the render-thread decision of
[#1855](https://github.com/thnak/Tessera/issues/1855) can still choose either answer.

### 3. The four paths become graph configurations; ADR-083 is folded in

`prepare_paint_target` and the four branch trees are deleted and replaced by graph **configurations**
built from the same inputs the driver already has (redraw plan/damage, `renderScale`, glass nodes,
MSAA policy, `runtime.frameTarget`, view transition, swapchain capabilities, oversized window
region). The configurations are:

| Configuration | Passes | Produces |
|---|---|---|
| direct full redraw | clear + batched 2D UI pass into the acquired swapchain image | today's direct path |
| adaptive scale | batched 2D UI pass into an offscreen target at `renderScale`, scaled composite into the swapchain image | today's scaled path, now with damage regions and on oversized swapchains |
| glass | UI pass into the persistent/offscreen target, backdrop copy/blur passes, composite into the swapchain image | today's glass path; glass + 4x MSAA now legal |
| 4x MSAA | multisampled UI pass, resolve, present pass into the swapchain image | today's MSAA path; glass + MSAA works |
| persistent frame target (ADR-083) | partial UI pass with `LoadOp::Load` over the window-owned persistent target, damage-only composite pass with per-image bookkeeping and retention-canary probe | the `hybrid`/`always`/`off` modes; the target, canary resources and composite are graph resources/passes |
| view transition compose | A/B target composition pass and its blit/copy | the existing view-transition frame |

Rules carried over wholesale from ADR-083 (its decision points 1-11, amendments and follow-ups):
the hybrid rule (a full redraw with scale 1 and no glass paints directly and marks the target
stale); damage-only composite after the retention canary is Verified with whole-target fallback; per
swapchain image damage age bookkeeping and reset on swapchain recreation; window-region clipping on
oversized targets; target replacement deferred until readers finish; partial frames keeping the
full-quality extent; and the planner being cheap, allocation-free, observable and forceable. The
`runtime.frameTarget` values `off`/`hybrid`/`always` remain the planner's configuration/forcing knob,
not an old code path. Damage-aware presentation is a graph configuration: damage regions feed the
paint and composite pass regions, and the existing full-redraw triggers stay unchanged.

Previously excluded combinations work because they are independent pass/resource choices:
adaptive render scale composes only the window-sized region and therefore works on the oversized
swapchain; glass reads its backdrop from the persistent/multisampled resolve resource, so glass and
4x MSAA compose.

### 4. OS compositor layers for special surfaces

Ordinary UI still renders into one window target per frame. Special surfaces may instead be
presented as **OS layers** through an additive HAL/platform seam owned by the window and the
process platform of ADR-142: a layer description (extent in physical pixels, alpha mode, z-order,
hit-test/input policy, visibility/opacity/transform) and a layer presentation target whose frames
are scheduled by the same graph and frame pacer as the UI target. The platform backend owns the OS
objects: Windows uses DirectComposition visuals and composition swapchains attached to the window;
Wayland uses `wl_subsurface` surfaces with synchronized commits and input regions; X11 has no OS
compositor layer protocol, so special surfaces either sample an imported external texture inside
the window target (#1302) or use a child window (`NativeHost`, #1848) — documented, not hidden;
Core Animation on macOS is post-V1 (V1 targets Windows and Linux per AGENTS.md); Web/Wasm composes
in one target with imported textures because there are no OS layers.

Graph relation: a layer's presentation target is an imported/persistent graph resource with its own
present pass; an external surface sampled by UI is an imported texture resource (#1302). Layers share
the window's frame pacing, idle rule (no layer or UI presents when nothing changed), damage
tracking, occlusion/hide behavior, device-loss recovery and parity gate. Z-order and hit-testing
between UI and a layer obey the platform rules and the `NativeHost` airspace decision of #1848;
ordinary UI content is never tiled into OS layers.

### 5. Backends

| Backend | Graph lowering |
|---|---|
| Vulkan (Windows, Linux; lavapipe goldens) | `VkImageMemoryBarrier`/`VkBufferMemoryBarrier`, dynamic rendering, queue-family ownership, timeline semaphores |
| D3D12 (Windows, native lane) | `ID3D12GraphicsCommandList::ResourceBarrier` (enhanced barriers when available), allocator alignment for aliasing, fences |
| WebGPU (Wasm design-time) | Backend tracks usage/state; graph transitions lower to usage scopes and pass encoders (no explicit barrier API) |
| Metal (macOS, post-V1 advisory) | Encoder boundaries, hazard tracking and `MTLEvent`; mapping only, not gating |
| Null (deterministic tests) | Records the compiled plan: pass order, transition ops, transient allocations/aliases, queue edges, copies and presents |

The graph compile and barrier-derivation tests use the null backend and run everywhere; Vulkan
validation (synchronization validation) and D3D12 lanes prove the lowered barriers on real devices.

### 6. Diagnostics and observability

Compiled-plan cache hits/rebuilds, per-configuration selection and reason, culled passes, transition
and barrier counts, transient pool usage/aliases, and per-pass GPU/CPU timings are added to the
existing structured diagnostics and trace spans (ADR-022). Static UI still idles with zero presents
and zero wakeups.

### 7. Parity gate

A landing that replaces an old path lands its replacement in the same PR; `main` never carries both
for the same job. It merges only when all of the following hold (Windows locally, Linux/lavapipe and
the matrix in CI):

1. **Goldens byte-identical.** Every file under `tests/golden/` (including the lavapipe GPU goldens
   and CPU-canvas goldens) compares equal with no tolerance change and no regenerated image in the
   landing.
2. **Idle unchanged: zero presents, zero wakeups.** The existing idle tests pass with unchanged
   meaning (`app_idle_tests`, `runtime_timer_park_tests`, `hal_wake_source_tests`, window wait/scroll
   wake tests and the tray-app group-loop case), and the window frame tests
   (`app_window_frame_target`, `app_window_render_scale`, `app_window_view_transition`,
   `app_window_recovery`, `app_window_resize`) are ported keeping every assertion; deleting an idle
   or equivalence assertion is not a port.
3. **Benchmarks not slower.** Frame-time and idle numbers from `--bench` on the standard scenes and
   the idle CPU/wake counts sampled with `tools/bench/sample_process.py`, compared with a baseline
   from `origin/main` on the same machine in `hybrid` and `off` modes; a slower median or p99, more
   idle wakes, or larger idle RSS fails. A tie passes. Numbers go in the landing's body.
4. **Everything else green:** format, lint, warnings-as-errors on gcc, clang and MSVC, docs checks,
   `check_decisions.py`, `gates.py`, version policy for any RHI minor bump, and the public-API
   baseline updated by script for the new public headers.
5. **No parallel path:** in the landing that removes the old paths, a repository search for the
   removed symbols (`prepare_paint_target`, `PaintTarget`, the four branch paths in
   `window_frame.cpp`) returns nothing, and no flag, macro or CMake option selects old versus new.

If the gate cannot be met the landing is reworked or reverted, never merged with a waiver; the gate
is not edited by the landing that needs it.

### 8. Migration plan: ordered landings

| # | Landing | Acceptance (in addition to the gate) |
|---|---|---|
| 0 | **This ADR and design note.** Metadata: amend ADR-003; supersede ADR-083; update the docs index and generated ADR registers. | docs checks, decisions gate, link/fence/size checks |
| 1 | **Graph model and compiler.** `FrameGraph` builder, resources/passes, validation, culling, dependency ordering, cycle detection, compile cache key; null-backend deterministic recording of pass order and culled passes. No product code calls it yet, so no job has two paths. | unit tests on the null backend for validation errors, culling, ordering/ties/cycles, determinism and no per-frame allocation |
| 2 | **Transitions, barriers and resources.** Abstract resource states; per-pass transition/barrier derivation and batching; render-pass grouping; transient lifetimes, bounded pooling and aliasing; imported/persistent/external resources; additive defaulted RHI minor seam plus Vulkan/D3D12/WebGPU/null implementations and conformance (Metal mapping when enabled). | null-backend barrier/transition tests; Vulkan synchronization-validation clean; version bump and `rhi.md` update; existing RHI tests unchanged |
| 3 | **Wholesale replacement of the frame paths.** Four paths and the persistent frame target as graph configurations; `prepare_paint_target` deleted; damage-aware presentation; `runtime.frameTarget` planner; view transition compose as a graph pass; combined adaptive+oversized and glass+MSAA work. | parity gate in full; combinations covered on lavapipe; goldens byte-identical; idle zero presents; benchmarks within gate; removed symbols absent |
| 4 | **Feature nodes and resources.** #1850 underlay/overlay graph nodes (damage-aware, raw-API escape as an explicit extension), #1302 external texture resource, #1835 tiled pyramid passes, #1836 compute debayer, Stage 3D, `NodePaintHook` offscreen, #1848 NativeHost — each landed as a graph pass/resource with its own tests, no branch added to the old path. | each feature issue's acceptance plus the parity gate |
| 5 | **OS compositor layers for special surfaces.** Platform layer seam, DirectComposition on Windows per-window layers and composition targets, Wayland subsurfaces; X11 fallback documented; layer frame pacing, idle, hit-test/input and device-loss recovery; Web composes in-target. | platform tests with synthetic layers; special-surface sample/test on Windows and Wayland-capable Linux; static UI zero presents; parity gate |
| 6 | **Async compute and diagnostics.** Measured compute-queue placement with conservative fallback; per-pass traces/timings and graph diagnostics counters; docs sweep (`frames.md` section 4, `rhi.md`, `window-resize.md`, `performance.md`, `runtime-config-v1.md`, `docs/README.md`) and deletion of dead helpers. | measurements recorded; docs checks; symbol search of removed helpers empty |

Landings 1 and 2 add a lowering layer no product path calls yet; landing 3 is the wholesale switch
and leaves no old branch on `main`. Landings 4 and 5 depend on the graph layer and may interleave
with the feature issues' own dependencies; they still follow this ADR's parity gate.

### 9. Amendments to earlier ADRs

- **ADR-003** (thin RHI plus batched 2D): the RHI stays thin and remains the only GPU seam; the
  frame graph lives **above** it and owns pass ordering, resource lifetimes, aliasing, state
  transitions and queues. The RHI gains only a defaulted additive minor for abstract state
  transitions/pass declarations; it does not gain graph types or policy. A status note points here.
- **ADR-083** (persistent frame target): superseded and folded in. Its persistent frame target,
  hybrid planner, damage-only composite, retention canary and resize rules become graph resources,
  configurations and passes (section 3). A status line points here.
- **ADR-018 / ADR-020** (dirty rendering/pacing; window resize/lifecycle): their frame-pacing,
  damage, idle and swapchain-recreation decisions stay in force; the ownership of presented-frame
  pass selection and damage-aware presentation moves to the frame graph, and ADR-083's amendments of
  both carry forward. Status notes point here.

### 10. Freeze list

From the acceptance of this ADR until landing 3 merges, these change only as part of a landing above:

- `src/app/window_frame.cpp`, `window_present_targets.cpp`, `window_paint_target.hpp`,
  `frame_target.{hpp,cpp}`, `scaled_targets.{hpp,cpp}`, `composite_damage.{hpp,cpp}`,
  `retention_canary.{hpp,cpp}`, `window_view_transition.{hpp,cpp}`, and the presentation create/
  release half of `window_recovery.cpp`.
- `src/rendering/gpu/batched2d_renderer.*` pass-lifecycle branches that the frame path reaches
  (the renderer's existing pass/break/resume seams stay B1/B2-stable).
- New frame features (new offscreen branches, new blits/copies, new present paths) go to the graph
  and wait for its landing, never into `prepare_paint_target`.

Frozen means: bug fixes with a regression test are allowed and must be listed in the landing's body
so the rebase is visible. New features on these paths are not. `include/tessera/hal/**`,
`src/runtime/**` and the Yoga/layout files are outside this freeze and belong to other lanes (#1859,
#1851); the OS compositor seam of section 4 lands in its own landing 5.

### 11. Done when (issue #1854)

- The four current paths are expressed as graph configurations; combinations previously excluded
  (adaptive scale with oversized swapchain, glass + MSAA) work.
- Graph compile and barrier derivation are unit-tested on the null backend; goldens unchanged.
- #1850, #1835, #1836 and #1302 land as graph nodes/resources.
- Parity gate met: byte-identical goldens, idle tests unchanged (zero presents/wakeups), benchmarks
  not slower, no old and new path in parallel on `main`.

Consequences, alternatives and the design detail are in
[`docs/design/gpu/frame-graph.md`](../docs/design/gpu/frame-graph.md).

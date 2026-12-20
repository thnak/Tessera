# Frame graph above the RHI and OS compositor for special surfaces

Status: design note for [ADR-146](../../../decisions/ADR-146-frame-graph-and-os-compositor.md)
(accepted 2026-12-16, issue [#1854](https://github.com/thnak/Tessera/issues/1854)). The decision and
the ordered landings are in the ADR; this note records the rationale, the shapes and the limits.
Landing 1 (section 3-4 model and compiler, plan cache, null-backend recording), landing 2
(abstract transition derivation, transient lifetime/pool/aliasing planning, the additive RHI 1.31
transition seam with null/Vulkan/D3D12/WebGPU/Metal lowering, and executor-side transition
recording plus render-pass grouping) are implemented in `include/tessera/rendering/frame_graph/`,
`src/rendering/frame_graph/`, `include/tessera/rendering/rhi/resource_state.hpp` and the backends,
covered by the `frame_graph_compile`, `frame_graph_order`, `frame_graph_record`,
`frame_graph_resources`, `frame_graph_execute`, `frame_graph_grouping`, `frame_graph_vulkan`,
`resource_state_null` and `resource_state_vulkan` tests. Landing 3 (the window-path switch: the
window frame built as a graph configuration with paint and compose passes, and the hand-written
paint-target planner deleted) has landed too, with the parity-gate window tests unchanged. Landing 4
has started with the app-facing underlay/overlay hooks of #1850
(`include/tessera/app/frame_layer_hook.hpp`): a hook records its own RHI commands into a graph pass
before or after the UI pass, with the frame target declared as the pass's resource; the remaining
feature nodes (#1302 external textures, #1835 tiled pyramid, #1836 compute debayer, Stage 3D,
`NodePaintHook` offscreen, #1848 `NativeHost`), layer measurements and the real OS backends remain
in landings 4-6. Landing 5 has started with the platform layer seam and the window-side registry:
`include/tessera/hal/compositor_layer.hpp` describes one OS layer (extent, alpha mode, signed
z-order, visibility/opacity/transform, hit-test policy), `Platform::compositor()` owns the
compositor object, `include/tessera/hal/manual_compositor.hpp` is the deterministic fake, and
`src/app/window_layer_registry.hpp` plus `window_layers.cpp` own the window's layer lifetime, the
present order, the idle rule and lazy device-loss recovery (`compositor_layer`,
`window_layer_registry` tests). DirectComposition and Wayland-subsurface backing and the
special-surface validation are next; the X11 fallback is documented in section 7. The diagnostics
half of landing 6 has landed: the graph counters, per-pass CPU timings,
per-pass trace markers and the RHI 1.34 per-pass GPU timestamp seam (section 4.1), with the window
driver publishing them through the diagnostics registry.
Related: [`rhi.md`](rhi.md), [`frames.md`](frames.md),
[`offscreen-layers.md`](offscreen-layers.md), [`../window-resize.md`](../window-resize.md),
[`../dirty-rendering.md`](../dirty-rendering.md), ADR-003, ADR-083 (superseded), ADR-142.

## 1. Where the graph sits

```text
UI: scene, style, layout, animation, paint pass     AppHost frame pipeline
        |                                                 |
        |  batched 2D / custom element / feature passes   |
        v                                                 v
frame graph (tessera::rendering::frame_graph)   <--- feature declarations
  declare passes/resources -> compile -> execute
        |
        v
RHI: Device, CommandList, Swapchain               (only GPU seam, stays thin)
        |
        v
Vulkan | D3D12 | WebGPU | Metal | Null           (API objects, layouts, memory, barriers)
```

The graph is a rendering layer above the RHI and above the batched 2D renderer's own pass lifecycle.
It knows passes, resources, states, lifetimes, pools and queue placement. It never names GPU API
objects, OS handles, layouts or native synchronisation primitives. The RHI keeps owning API objects,
memory, queue ownership and native barriers (ADR-003); the backend receives abstract
state transitions and pass declarations and lowers them.

## 2. Why the four hand-written paths cannot grow

Before landing 3, `WindowHost::Impl::prepare_paint_target` (`src/app/window_present_targets.cpp`)
picked one of four painting targets, and `WindowHost::Impl::render_and_present`
(`src/app/window_frame.cpp`) had one branch per target plus the persistent frame target of ADR-083
and view-transition composition. Landing 3 replaced both with the graph configuration in
`src/app/window_frame_graph.cpp`/`window_frame_passes.cpp`; the branches below are what it encoded:

- direct: `Batched2D` pass into the acquired swapchain image, present;
- adaptive scale: per-slot offscreen target at `renderScale`, linear `blit_target` into the image;
- glass: per-slot offscreen target at presented extent so the backdrop copy has a source, 1:1 blit;
- 4x MSAA: per-slot multisampled target, `present_target` sampled quad into the image;
- persistent frame target (ADR-083): partial `begin_damaged` with `LoadOp::Load`, damage-only
  `copy_target_regions`, retention canary probe, hybrid direct full-redraw mode;
- view transition compose: A/B targets composed into the persistent target then copied.

The branches are mutually exclusive and each repaints the whole window. New work (underlay/overlay
hooks #1850, external textures #1302, tiled pyramid #1835, compute debayer #1836, Stage 3D, glass,
`NodePaintHook` offscreen, `NativeHost` #1848) would multiply the combinations by the same factor
grid and table were glued onto the old engine (#1851). The graph replaces the branch tree with declarations:
a feature adds a pass and declares its reads and writes, and the compiler derives the rest.

## 3. Graph model

Public headers live in `include/tessera/rendering/frame_graph/`, implementation in
`src/rendering/frame_graph/`, namespace `tessera::rendering::frame_graph`. One primary type per
header (code-style.md); no header includes any backend or third-party GPU header. The shapes below
fix the model; names may move in review, ownership and allocation rules may not.

```cpp
// Handles: stable names within one builder, small copyable values.
enum class ResourceKind : std::uint8_t { Texture, RenderTarget, Buffer, ExternalTexture, PresentTarget };
enum class ResourceLifetime : std::uint8_t { Transient, Persistent, Imported };
enum class PassKind : std::uint8_t { Graphics, Compute, Transfer, Present, Custom };
enum class Queue : std::uint8_t { Graphics, Compute, Transfer };
enum class ResourceState : std::uint8_t {
    Undefined, ShaderRead, ColorAttachment, DepthAttachment,
    TransferSrc, TransferDst, StorageRead, StorageWrite, Present,
};

struct ResourceDesc {
    ResourceKind kind = ResourceKind::RenderTarget;
    ResourceLifetime lifetime = ResourceLifetime::Transient;
    rhi::Extent2D extent{};            // textures and render targets
    rhi::TextureFormat format = rhi::TextureFormat::R8G8B8A8Unorm;
    std::uint32_t sample_count = 1;
    std::uint32_t byte_size = 0;       // buffers
    bool side_effect = false;          // persistent writes, canary readback, external imports
};

struct ResourceAccess {
    ResourceId resource{};
    ResourceState state = ResourceState::ShaderRead;
};

struct PassDesc {
    PassKind kind = PassKind::Graphics;
    Queue queue = Queue::Graphics;
    std::string_view name;             // borrowed; diagnostics and traces
    bool side_effect = false;          // roots: present, custom hooks, probes
    std::span<const ResourceAccess> reads{};
    std::span<const ResourceAccess> writes{};
    void* user = nullptr;              // record callback context
};

class FrameGraph {
public:
    explicit FrameGraph(std::size_t max_resources, std::size_t max_passes); // reserves, never allocs later
    [[nodiscard]] ResourceId add_resource(const ResourceDesc&);
    [[nodiscard]] PassId add_pass(const PassDesc&);
    [[nodiscard]] std::expected<CompiledFrameGraph, FrameGraphError>
    compile(const CompileDesc&) const; // pure, deterministic, no allocation after reserve
    void reset() noexcept;             // keeps capacity
};
```

Rules:

- **No steady-state allocation.** The builder reserves its arrays at construction (`max_resources`,
  `max_passes`); `add_*`, `compile` and `reset` use those arrays and caller-supplied scratch. A
  compile plan is cached by `CompileDesc` key (extent, format, sample count, backend capability bits,
  configuration id, damage class) and rebuilt only when the key or generation changes. Pass
  callbacks are plain function pointer/context pairs, not `std::function`; no RTTI.
- **Resources** are transient (allocated and released inside the frame), persistent (kept across
  frames: window frame target, retention canary probe/buffer, persistent caches) or imported
  (owned outside: acquired swapchain image, external texture import, OS layer target). Imported
  resources declare their capacity and validation rejects uses able to exceed it.
- **Passes** declare every read and write with its target state. A pass that reads and writes the
  same resource must declare an allowed in-pass usage (none in V1; a copy/blur sequence is two
  passes). Present/side-effecting passes are roots. Graphics passes name their color/depth
  attachments through their writes; clear/load store comes from the resource's description or an
  explicit attachment view.
- **Validation** returns `std::expected<CompiledFrameGraph, FrameGraphError>` with a stable error
  code and the offending pass/resource id: unknown id, missing write for a read, conflicting states,
  transient used after release, imported extent/format mismatch, capacity exceeded, dependency cycle,
  unsupported queue capability. Compile never throws on the frame path (ADR-025 boundary).

## 4. Compilation pipeline

1. **Cull.** Walk backwards from every root (side-effecting present/custom pass) through resource
   producers; a pass that neither produces a needed value nor has a side effect is dropped. Culled
   passes appear in diagnostics counters, never in the plan.
2. **Order.** Build a dependency graph from declared accesses: writer→reader (RAW), reader→writer
   (WAR), writer→writer (WAW), plus explicit queue/execute edges. Topological sort uses declaration
   order as the deterministic tie-break; a cycle is a compile error naming the passes. The
   conservative order is always legal.
3. **State timeline and barriers.** Each resource has a state sequence: initial state (imported
   description, persistent state from last frame, or undefined for a fresh transient), every use's
   required state, and final state. Adjacent uses with the same state need no transition; otherwise
   the compiler emits a transition at the earliest safe boundary (just before the producer/consumer
   pass), batches transitions that touch the same stage scope into one list, and splits/ends render
   passes around transitions the API cannot do inside a pass. Across queue families (async compute)
   it emits release/acquire ownership edges in addition to the state transition. The plan records
   abstract transitions only; backends lower them to native barriers.
4. **Render-pass grouping.** Consecutive graphics passes that share compatible attachments and
   need no intervening transition merge into one render pass where the backend has render-pass
   objects (Vulkan dynamic rendering, WebGPU pass encoder). A pass that samples an attachment of the
   currently open pass forces a break (the same rule `Batched2DRenderer::break_pass` already
   implements for glass). The compiler emits `RenderPassGroup`s for Graphics passes with exactly one
   color-attachment write (RenderTarget/PresentTarget, no DepthAttachment write, no multiple color
   attachments) that are adjacent, share the attachment and have an empty transition batch; every
   other pass carries `kInvalidFrameGraphIndex` and its callback owns its RHI pass/commands. The
   executor opens one render pass per group and calls its callbacks inside it.
5. **Transients and aliasing.** Each transient gets a lifetime interval `[first pass, last pass]`
   over the ordered plan. Targets are bucketed by extent/format/samples/usage and served from a
   bounded, retained pool; a target is reused only after its last reader completed (frames-in-flight
   rule of the existing offscreen pool). When the backend reports memory aliasing, intervals that
   do not overlap may share one allocation with the required alignment; otherwise the pool returns
   distinct resources. Bucket growth and alias offsets follow fixed rules so memory stays bounded
   and a live resize inside headroom allocates nothing.
6. **Queues and async compute.** A pass is placed on the compute queue only when the backend and
   device report async compute and the pass-declared queue edge is legal. The conservative schedule
   (one graphics queue in topological order) is always available and is the default until
   measurements show a win; compute never writes a swapchain image (ADR-083 constraint carried over).
7. **Plan output.** `CompiledFrameGraph` holds ordered pass records, resolved resource bindings,
   per-pass transition lists, transient allocation descriptors (pool slot or alias offset), queue
   edges and timing/trace hooks. It is plain data plus pointer-sized record callbacks.

### 4.1 Diagnostics, per-pass timings and traces

Landing 6 (issue #1854) exposes what a plan chose and did through the existing diagnostics registry
([`diagnostics.md`](../diagnostics.md) section 5.1). `frame_graph::FrameGraphDiagnostics`
(`frame_graph_diagnostics.hpp`) registers fifteen stable metrics once, then accumulates one relaxed
add per counter, so a frame path allocates and blocks nothing:

| Metric | Kind | Meaning |
|---|---|---|
| `gpu.frame_graph.passes_executed` | counter | live passes recorded, per frame |
| `gpu.frame_graph.passes_culled` | counter | passes the compiler culled, counted per plan selection |
| `gpu.frame_graph.transitions` | counter | abstract transitions derived (pass batches + terminal), per frame |
| `gpu.frame_graph.transition_batches` | counter | non-empty transition batches commanded, per frame |
| `gpu.frame_graph.transients_created` | counter | transients a newly compiled plan created |
| `gpu.frame_graph.transients_reused` | counter | transients a cached plan served again |
| `gpu.frame_graph.transients_aliased` | counter | planned transients that share an aliasing group |
| `gpu.frame_graph.plan_cache_hits` | counter | frames whose plan came from the cache |
| `gpu.frame_graph.plan_cache_misses` | counter | frames that recompiled |
| `gpu.frame_graph.pass_cpu_ns` | counter | cumulative CPU time recording passes (nanoseconds) |
| `gpu.frame_graph.gpu_pass_samples` | counter | per-pass GPU intervals read |
| `gpu.frame_graph.gpu_pass_unavailable` | counter | per-pass samples the device could not produce |
| `gpu.frame_graph.configuration` | gauge | last chosen configuration bits |
| `gpu.frame_graph.underlay_hook` | gauge | 1 when an underlay hook is registered |
| `gpu.frame_graph.overlay_hook` | gauge | 1 when an overlay hook is registered |

Nothing is recorded until a plan is selected or a frame is recorded, so a driver that never paints
keeps the zero accounting. The plan cache is keyed by the `CompileKey`, which carries both the
presented extent and the pass target's extent (`target_extent`): a render-scale change declares
different target resources and must miss. A hit re-binds each compiled pass's `user` pointer from
the freshly built graph (`CompiledFrameGraph::rebind_pass_users`); the shape is cached, a previous
frame's context is never reused.

`record_frame_graph()` takes an optional `FrameGraphRecordDiagnostics`. When present it writes one
`FrameGraphPassTiming` per live pass (name, CPU milliseconds) into caller-owned storage, emits one
`Instant` trace marker per pass on the CPU track in compiled pass order (TESSERA_ENABLE_TRACING; the
no-op recorder costs a branch), and fills the execution counters. Callbacks receive the existing
`FrameGraphPassContext`; timing brackets the callback only, so pass-own commands are included and
transition/group bookkeeping is not.

Per-pass GPU timestamps are the additive RHI 1.34 seam: a command list arms
`begin_gpu_pass_timestamps(slot, pass_count)` before the first command, the executor writes each
self-managed pass's begin/end pair, and the completed intervals are read with `gpu_pass_time_ms`
after `is_complete()` returns true. The read uses the same bounded device ring and never waits
(no `VK_QUERY_RESULT_WAIT_BIT`, no fence); a device without usable timestamps, a pass the executor
brackets in a managed render pass, or an unusable pair keeps the CPU number and counts one
unavailable sample. The window driver arms the ring next to the existing frame pair, publishes each
readable interval as a GPU-track `Complete` event named for its pass, and copies the last completed
frame's timings into `WindowFrameStats::frame_graph_pass_timings`.

## 5. Execution and the additive RHI seam

Execution walks the compiled plan and records RHI commands into one `CommandList` (or one per
queue when async compute is enabled). `record_frame_graph(plan, commands, bindings, scratch)` takes
a `FrameGraphResourceBinding` span indexed by ResourceId (validated against each used resource's
kind, extent, format, sample count or byte size) and a caller-owned transition scratch span, emits
each pass's compiled transition batch through `CommandList::transition_resources()` before the pass
(in one call per batch, outside render passes) and the terminal batch after the last pass, and opens
one render pass around each `RenderPassGroup`. Its optional fifth argument is the
`FrameGraphRecordDiagnostics` of section 4.1 (trace markers, per-pass CPU timings, execution
counters). Callbacks of executor-managed Graphics passes record
draws inside that open pass; non-Graphics/custom callbacks own their RHI pass/commands. Refusals
(bad/missing binding, invalid transition, short scratch, invalid plan) return false before recording
any command. Passes that are the batched 2D renderer will call its existing
`begin`/`begin_damaged`/`break_pass`/`resume_pass`/`end` seam into the resolved target once the
landing-3 switch wires them; transfer and present passes call
`copy_target_region(s)`/`blit_target`/`present_target`; custom hooks receive an opaque graph pass
context and record RHI commands.

To let the graph derive transitions instead of relying on the backend's per-operation implicit
layout changes, the RHI gains one additive defaulted minor (next free number per ADR-049) with an
abstract state-declaration surface, for example:

- `CommandList::transition_resources(std::span<const ResourceTransition>)`, a batched set of
  (resource, before-state, after-state) pairs recorded outside a render pass, lowered by each
  backend to its native barriers;
- pass-boundary attachment declarations already expressible through `begin_render_pass`, extended
  only where a pass-level state is missing (depth, storage, present);
- queue dependency/signal edges only used by the async-compute landing.

Every new method defaults to a no-op/throw so backends that do not implement it compile and behave
unchanged; the null backend records transitions, pass order, transient acquire/release and queue
edges into its deterministic command log, which is the test oracle for compilation. Vulkan lowers
to `VkImageMemoryBarrier`/`VkBufferMemoryBarrier` with dynamic rendering; D3D12 to resource
barriers; WebGPU keeps backend-tracked states and uses usage scopes/pass encoders; Metal maps to
encoder boundaries and hazard tracking when enabled; lavapipe validation with synchronization
validation is the correctness gate.

### 5.1 Underlay and overlay hooks (#1850)

The app-level escape hatch has a first-class place in the graph. `WindowHost::set_underlay_hook`
and `set_overlay_hook` take a `FrameLayerHook`: a record callback plus an optional `wants_frame`
query and a borrowed user pointer, all plain function pointers (no `std::function`, no allocation).
A hook's commands run in a graph pass that writes the frame-target resource the UI pass paints into
(the persistent frame target, the scaled/MSAA target, or the acquired image on the direct path), so
the compiler orders it strictly before (`underlay`) or after (`overlay`) the paint pass through the
write/write edges and derives the target's transitions.

The hook declares how it leaves the target: `FrameLayerUsage::ColorAttachment` for a hook that
opens its own render pass (the underlay owns the clear on a full frame, and the UI pass then loads
instead of clearing it away), `TransferWrite` for a transfer-only hook, which the graph transitions
to `TransferDst` before the pass. The context carries the device, the target, the window-sized
`presented` region, the clear colour, and on a damage-only frame the target-pixel `damage` regions,
so a layer redraws only what the frame replays. The hook owns any additional RHI resources it
creates and must create them once, not per frame.

Damage and idle follow ADR-018 unchanged. Registering a hook does not request a frame:
`wants_frame` is polled once per driver iteration before the frame decision, and only a true answer
requests a repaint (a full one, because a raw hook declares no damage regions). An idle static UI
with a hook registered but not requesting therefore still presents zero frames. Changing a hook
takes effect on the next painted frame; `AppHost::request_full_repaint()` forces one.

The raw-API escape (a hook handed a native command buffer or API object outside the graph) is
deliberately not part of this landing: the hook records RHI commands, the graph owns the pass, the
resource states and the ordering. It is the documented follow-up when an app needs a command the RHI
cannot express.

## 6. The four paths and ADR-083 as configurations

The driver keeps the inputs it already has and asks the graph planner for a configuration:

| Current branch in `prepare_paint_target` | Graph configuration |
|---|---|
| direct into acquired image | single UI graphics pass writing the imported swapchain image, present root |
| adaptive scale offscreen + `blit_target` | UI pass into transient/pooled target at scaled extent, scaled composite pass into the swapchain image |
| glass offscreen + 1:1 blit | UI pass into target holding backdrop, backdrop copy/blur passes (existing offscreen pool seam), composite into swapchain image |
| 4x MSAA + `present_target` | multisampled UI pass, resolve, present pass into swapchain image |
| persistent frame target `off`/`hybrid`/`always` (ADR-083) | imported persistent frame-target resource in the graph; partial pass with `LoadOp::Load` over damage regions; composite pass with per-image damage list and canary probe pass; direct full-redraw configuration marks the target stale |
| view transition compose | A/B resources and composition pass feeding the composite/present pass |

Because configurations are combinations of independent resource/pass choices:

- **adaptive scale on an oversized swapchain:** the composite pass reads only the window-sized
  region of the scaled target and writes only the window region of the image, so the resample no
  longer stretches the whole oversized image (#1270 closed by construction);
- **glass + 4x MSAA:** the multisampled target's resolved image is the backdrop copy source, so the
  glass passes read the resolve resource rather than allocating a second target;
- **damage-aware presentation:** the `RedrawPlan` sets the regions of the UI pass and composite
  pass; partial redraw over the persistent target is a configuration, not a special branch.

ADR-083 rules are preserved verbatim in the planner: hybrid full redraw paints directly and stale
marks the target; partial frames keep full-quality extent; damage-only composite requires a Verified
retention canary and falls back to whole-target; image ages reset on swapchain recreation/size
change; deferred target replacement; the planner is cheap, allocation-free, observable (chosen
configuration and reason in diagnostics) and forceable by `runtime.frameTarget`.

## 7. OS compositor layers for special surfaces

Ordinary UI renders into one window target per frame. Only **special surfaces** may be separate OS
layers: video/external surfaces (#1302), `NativeHost` child windows (#1848) and underlay/overlay
hooks (#1850). Tiling UI content into OS layers is explicitly out of scope.

Seam (landing 5, after the platform refactor of ADR-142): the process platform owns the OS
connection and compositor object; the window owns layer lifetime and surface association. An
additive HAL interface describes a layer (physical pixel extent, alpha mode, z-order relative to the
UI target and other layers, visibility/opacity/transform, hit-test/input policy: pass-through,
input-owning native child, or UI-owned region). A layer's presentation target is obtained through
the RHI's existing surface/swapchain path with a platform-provided native handle, or through an
external-texture import when the content is sampled inside the UI target.

| OS | Special-surface layer | Fallback |
|---|---|---|
| Windows | DirectComposition visual tree attached to the HWND; UI target and each special surface are visuals with composition swapchains; dirty/opacity/transform via visuals | none needed; native child HWND for `NativeHost` is handled per #1848 |
| Wayland | `wl_subsurface` with its own buffer/swapchain, synchronized commit with the parent, input region and position from layout (landed; see backing status) | native child surface where subsurface semantics cannot express the content |
| X11 | no OS compositor layer protocol | external texture sampled in the UI target (#1302) or child window (#1848) |
| macOS | Core Animation layer (post-V1, advisory) | in-target composition |
| Web/Wasm | no OS layers; compose in one target through imported textures | in-target composition |

Graph relation: a layer target is an imported/persistent resource with its own present pass; an
external surface sampled by UI is an imported `ExternalTexture` resource. Layer frames share the
window's frame pacer, damage/idle rule (nothing changed means no UI and no layer present), occlusion
and hide behavior, and device-loss recovery. Z-order and hit-testing obey the platform's airspace
rules and the `NativeHost` decision (#1848); UI layout never moves into the OS compositor.

Status (landing 5). The seam, the fake, the window-side registry and the Wayland backing are on
main: `hal::CompositorLayer`/`hal::Compositor` and `Platform::compositor()` (null is the documented
in-target fallback), `hal::ManualCompositor` (records every call and produces the canonical
`(z_order, creation sequence)` order), and `WindowHost::compositor_layers()` (`include/tessera/app/window_compositor_layers.hpp`) with
`create`/`destroy`/`find`/`mark_dirty` over `WindowLayerRegistry`. The Wayland `wl_subsurface`
backing is described under "Backing status" below. A layer is dirty only when its content changed. With no layers registered the frame plan, goldens and idle
behavior are byte-identical to the plain configuration, so the parity gate holds.

**Layer-only frames.** A dirty visible layer is its own frame cause: the driver chooses a
layer-only frame when the UI loop has nothing to present (no dirty nodes, no damage, no frame due),
presents exactly the dirty layers in z-order, and never acquires, paints or presents the UI target.
The layer's dirty state therefore never enters the UI damage rects or the redraw plan and never
marks the UI target stale or resets a persistent frame target's retention. A dirty UI alone keeps
today's behaviour; when both changed, the UI target presents first and the dirty layers follow in
z-order. The frame pacer and idle rule are shared: nothing dirty anywhere means zero presents, and a
layer-only frame advances the pacer like a UI frame. The chosen shape is recorded in the same
per-frame configuration sample the frame-graph planner reports
(`kFrameConfigurationLayerOnly`), so diagnostics and tests read one "what did this frame choose"
value; `WindowFrameStats` separates UI frames from dirty-layer presents.

An OS present is not a recorded command: landing 3 kept the window's own `swapchain::present` beside
the graph rather than inside a pass, and layer presents follow the same rule (`window_frame.cpp`,
after the UI present succeeds). A `PassKind::Present` graph node for layers becomes possible when
the executor owns presentation; until then the registry is the single present-order authority.

Producer (app-facing, landed). An app drives a layer through `CompositorLayerProducer`
(`include/tessera/app/compositor_layer_producer.hpp`), created with
`WindowHost::compositor_layers().producer(id)`. The producer owns the layer's presentation swapchain
and nothing else: a layer's `present_handle()` is the same opaque `NativeWindowHandle` a window hands
the RHI, so the existing swapchain path builds the child surface with no new RHI concept and the
surface family the device was created for applies unchanged. `acquire()` creates the swapchain
lazily from the layer extent and `(alpha mode → per-pixel alpha)`, retries the single `OutOfDate`
that a resize produces, and releases the target on `DeviceLost`/`SurfaceLost`; `present(image)`
queues the buffer and counts a `Suboptimal` as presented. The app renders into
`image_target(image)` with its own command list, presents the swapchain image, and then calls
`mark_dirty(id)`; the driver's layer-only frame (above) performs the `CompositorLayer::present()`
OS commit, so the producer never runs a frame, never touches the UI target, and never waits on the
device. Counters (`acquire_count`, `present_count`, `target_creations`, `device_losses`) make the
flow assertable without a backend. Device-loss recovery drops the target on `device_lost()`; after
the driver rebuilds the device and the layer recreates its handle, the app calls `rebind_device()`
and the next `acquire()` recreates the swapchain lazily, exactly as the registry recreates the
layer. On the deterministic path the same flow runs over `hal::ManualCompositor` (per-layer
`present_count` from the fake) and the null RHI device (its `NullSwapchain` acquire/present stats),
which is what `compositor_layer_producer` asserts; `compositor_layer_producer_wayland` exercises the
real Vulkan child-surface acquire/render/present under headless weston.

Backing status (Wayland, landed). The Wayland backend implements the seam: `Platform::compositor()`
returns a process-level object that binds `wl_compositor` and `wl_subcompositor` on the shared
display (plus `wp_viewporter`/`wp_alpha_modifier_v1` when advertised), and each layer gets a child
`wl_surface` plus `wl_subcompositor_get_subsurface(parent_surface, surface)` on the window's
surface. The child is `set_sync`; its state, including the buffer the RHI swapchain attaches through
`present_handle()`, is applied by the parent's commit, which `present()` issues after the UI target
(hiding commits a null buffer). `set_position` carries the layer transform, a `wl_region` carries
the hit-test policy's input region (an empty region for pass-through and UI-owned regions, the whole
surface for a native child), the opaque region covers an `Opaque` layer, and
`place_above`/`place_below` build the seam's `(z_order, creation sequence)` stack. Per-layer scale
uses `wp_viewporter` and opacity uses `wp_alpha_modifier_v1`; where a compositor advertises neither,
the layer keeps its 1:1 placement and stays fully opaque (reported once), because the seam permits
leaving the field unapplied rather than failing the frame. `Straight` alpha is not representable in
a Wayland buffer without a conversion, so layer creation returns `Unsupported` honestly instead of
mis-multiplying the channels. Teardown destroys the sub-surface, the child surface and the optional
objects; device-loss recovery is the no-op path (Wayland presentation has no device object). The
backing is verified twice: `window_wayland_layers_fake_tests` drives the real client against the
in-process fake compositor and asserts every request (creation, sync, position, regions, stack,
null-buffer hide, per-layer commits), and `window_wayland_layers` runs the same contract against a
real compositor (headless weston with `--backend=headless-backend.so`) and skips cleanly where none
is reachable.

DirectComposition on Windows is the next backing slice (visual tree attached to the HWND,
composition swapchains, dirty/opacity/transform through visuals).

X11 has no OS compositor layer protocol. It uses the documented fallback: sample an imported
external texture inside the UI target (#1302) or use a native child window (`NativeHost`, #1848).
Web/Wasm composes in one target with imported textures. Neither platform reports a compositor, so
`create_compositor_layer` returns an invalid id and reports once; callers fall back, never silently
lose the surface.

## 8. Testing plan

- **Unit / null backend (`tests/gpu/frame_graph/`):** declaration validation errors, culling of
  dead passes and roots that are side-effecting, topological order including deterministic
  tie-breaks and cycle errors, transition/barrier derivation and batching across pass boundaries,
  render-pass grouping, transient lifetime intervals and aliasing (only disjoint lifetimes, pooled
  reuse bounded), compile-plan cache hit/rebuild and no steady-state allocation (allocation probe),
  deterministic null command log for pass order/transitions/copies/presents.
- **Diagnostics (landing 6, `frame_graph_diagnostics`):** a known null-backend graph asserts the
  executed/culled pass, transition, batch and transient counters, the plan-cache hit/miss pair, the
  per-pass CPU timing array in compiled order, the `Instant` trace marker order (with tracing on),
  the unavailable-sample accounting for a device without timestamps, and the zero accounting of a
  diagnostics object no graph used. `frame_graph_diagnostics_vulkan` arms the frame and per-pass
  timestamp rings on lavapipe, submits, and reads nonzero intervals without waiting.
- **Backend conformance:** Vulkan/lavapipe synchronization-validation clean for the compiled plan
  transitions; D3D12 barriers on the native lane; WebGPU mapping tests for usage scopes.
- **Parity (landing 3):** byte-identical goldens under `tests/golden/`, ported window tests with
  every assertion (`app_window_frame_target`, `app_window_render_scale`, `app_window_view_transition`,
  `app_window_recovery`, `app_window_resize`), idle tests unchanged, benchmarks (hybrid and off) not
  slower against an `origin/main` baseline, and symbol search empty for removed old-path symbols.
- **Feature landings:** each #1850/#1302/#1835/#1836/#1848 feature adds its own graph node tests and
  keeps the parity gate. The underlay/overlay hooks (#1850) landed with
  `app_window_frame_layers_null` (null backend: pass order underlay -> paint -> overlay -> compose,
  the declared `ColorAttachment`/`TransferDst` target states, the derived barriers, the recording
  order, and the cleared-hook byte-for-byte return to the plain configuration) and
  `app_window_frame_layers` (lavapipe: a red underlay clear and a white overlay quad around the UI
  prove the underlay -> UI -> overlay readback order, a non-requesting hook presents nothing, and
  unregistering plus a full repaint restores the plain frame byte-for-byte, validation-clean). The
  hands-on sample is [`samples/frame_layers`](../../../samples/frame_layers/README.md): an animated
  underlay clear with a moving band under an opaque card and a translucent panel, plus an overlay
  marker, and its `frame_layers_golden` pins the composited lavapipe frame at
  `tests/golden/gpu/frame_layers.png` and asserts the underlay shows through the translucent panel
  but not under the opaque card. The real-GPU Direct3D 12 acceptance is the Windows lane's.
- **OS compositor (landing 5):** deterministic layer-seam tests with a fake platform (z-order,
  layer lifecycle, visibility, idle zero presents, device-loss recovery) — `compositor_layer` pins
  the seam and the fake, `window_layer_registry` pins the window's lifetime/present/idle/recovery
  rules; DirectComposition on Windows and Wayland subsurface on Linux; documented X11 fallback.

## 9. Consequences and alternatives

Expected gains: one frame path instead of four; previously excluded combinations work; new features
declare passes instead of branching the window frame; per-pass timings and graph diagnostics
come for free; the persistent frame target and retention rules live in one model.

Costs: compile must be cached and allocation-free; barriers/aliasing correctness moves above the
RHI and needs synchronization validation; ML-style render-pass grouping and aliasing capabilities
must degrade cleanly on backends without them (WebGPU, null); OS compositor layers add a platform
surface seam that only some platforms can implement; one additive RHI minor is required.

Alternatives rejected: keeping four paths and adding a fifth per feature (the current problem);
putting the graph inside the RHI (violates ADR-003's thin RHI and single-seam rule; backend
policy); automatic pass reordering without declared reads/writes (fragile); tiling ordinary UI into
OS layers (compositor complexity and platform variance; not in scope — special surfaces only).

## 10. Conservative readings recorded for implementation

- Exact type/field/method names in section 3 and 5 may be adjusted in the landing that introduces
  them; the rules (above-RHI boundary, no steady-state allocation, null deterministic recorder,
  `std::expected` compile errors, defaulted RHI methods) may not.
- Until the additive RHI minor exists, landings 1 and 2 are a library no product path calls;
  landing 3 switches the window paths in one wholesale change and deletes `prepare_paint_target`.
- `runtime.frameTarget` keeps its `off`/`hybrid`/`always` values as the planner's forcing knob so
  the parity gate and measurement baseline can compare old and new builds.
- X11 OS-compositor layers are not claimed; special surfaces use external-texture sampling or a
  child window there, documented rather than emulated. Core Animation and Metal stay post-V1 /
  advisory; V1 gating lanes are Vulkan/D3D12/WebGPU/null.
- Async compute is scheduled by the graph only after per-machine measurement; the conservative
  single-graphics-queue schedule is always the fallback.
- The RHI minor number is allocated in the landing that adds the seam, not reserved here.

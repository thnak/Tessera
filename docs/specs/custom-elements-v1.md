# Custom native elements v1

Status: proposed (Big Steps B2, C, and D, defined in [`AGENTS.md`](../../AGENTS.md#big-steps-group-work-dont-micro-step): runtime slice, compiler vertical slice, design-time preview). Slices 1-5 of issue #1432 are built: CPU core (`tessera_element`), scene bridge (`tessera_element_scene`) with offscreen RHI rendering, input routing, semantics and test-command queries (sections 3, 5, 7.1, 8, 9, 10, 11.1, 12).
Slice 6 reads the manifest, emits `elements.g.hpp`/`.g.cpp` and `elements.d.ts`, lowers `<CustomElement>`, and generates mounting, prop bags, custom-event/input sinks and the `ElementEvent` record for static, conditional-branch and list-template sites (section 4 below); the appfw `custom`/`assertCustom` protocol and release gating are built too (section 11.5).
Slice 7's null-RHI structural and lavapipe golden tests pass. Still open: inline composition and ADR-093 `native=` (#1393).
Decision:
[ADR-028](../../decisions/ADR-028-custom-native-elements.md) (custom native elements). Builds on
[`ir-v1.md`](ir-v1.md) (compiler intermediate representation),
[`shader-manifest-v1.md`](shader-manifest-v1.md) (shader interface manifest),
[`headless-automation-v1.md`](headless-automation-v1.md) (headless snapshot/action protocol), and
[`automation-ids-v1.md`](automation-ids-v1.md) (numeric `uiId` node ids).

Terms: **RHI** is the thin render hardware interface, the only GPU seam. **MSAA** is multisample
anti-aliasing. **Null RHI** is the no-GPU backend that records command stats. **lavapipe** is the
Mesa software Vulkan driver used for headless tests. **Golden** is a deterministic reference image
([`golden-tests-v1.md`](golden-tests-v1.md)). **Frames in flight** are frames the GPU is still
processing. **Capture/target/bubble** is the three-phase event dispatch of the scene graph
([`scene-graph.md`](../design/scene-graph.md)). **Error boundary** is the catch point for component
exceptions ([`error-boundaries-v1.md`](error-boundaries-v1.md)). See also the
[glossary](../reference/glossary.md).

A custom element is a **native C++ renderer** declared from JSX and resolved at compile time.
It is the escape hatch for custom shaders, high-performance 3D, and element-specific input,
without adding a JavaScript runtime, dynamic plugins, or a second UI model.

## 1. Goals and non-goals

Goals:

- Declare a native-rendered component in JSX with typed props/events.
- Give the implementation a low-level RHI/shader API for custom pipelines and 3D.
- Route input through the normal scene-graph capture/target/bubble pipeline, with element-local
  picking and custom events.
- Reuse elements like any deterministic component: multiple instances, keys, props/state,
  lifecycle, snapshots.
- Fast unit/headless tests without a window; deterministic structural and golden modes.

Non-goals:

- No arbitrary JavaScript in production, no `eval`, no runtime TSX parsing.
- No dynamic plugin ABI, `dlopen`, or runtime shader compilation.
- No raw Vulkan/WebGPU/OS handles in reusable elements.
- No custom element that owns the window, event loop, or whole app.
- Not a replacement for declarative UI; use it only where native rendering is required.

## 2. Declaration surfaces

| Surface | Location | Purpose |
|---|---|---|
| JSX use | `ui/**/*.tsx` | `<CustomElement element="..." />` |
| Element manifest | `ui/elements.json` | id, C++ class, props/events, shaders, render/input/test |
| Native implementation | `ui/elements/<Name>.cpp` | `tessera::element::CustomElement` subclass |
| Shader manifest | `tools/shaders/manifest.json` | shader interface, layouts, tests |
| Generated registry | `generated/elements.g.cpp` | compile-time factory table |
| Generated typings | `generated/elements.d.ts` | typed JSX props/events |

The JSX declaration is the only place the UI author names an element. The manifest is the
contract; the C++ class is the implementation.

## 3. Element manifest

`ui/elements.json`:

```json
{
  "elementsVersion": 1,
  "elements": [
    {
      "id": "Waterfall3D",
      "cppClass": "app::Waterfall3D",
      "source": "ui/elements/Waterfall3D.cpp",
      "props": [
        { "name": "intensity", "type": "float", "default": 0.8, "min": 0.0, "max": 1.0 },
        { "name": "camera", "type": "string", "default": "main" },
        { "name": "palette", "type": "color", "default": "#4cc9f0" }
      ],
      "events": [
        { "name": "select", "payload": { "id": "int", "position": "vec3" } }
      ],
      "input": ["pointer", "wheel", "key", "gamepad"],
      "focusable": true,
      "semantics": { "role": "image", "name": "Waterfall 3D" },
      "shaders": ["waterfall3d"],
      "pipeline": {
        "shader": "waterfall3d", "topology": "triangle_list", "depthTest": true,
        "depthWrite": true, "depthCompare": "less", "cull": "back", "blend": "opaque"
      },
      "render": {
        "composition": "offscreen", "mode": "onDemand", "colorFormat": "rgba8_unorm",
        "depthFormat": "d32_float", "samples": 1, "maxPixelSize": [4096, 4096]
      },
      "test": { "unit": true, "headless": ["structural", "golden"], "snapshot": true }
    }
  ]
}
```

Fields:

| Field | Required | Notes |
|---|---|---|
| `id` | yes | Unique static id; JSX `element` literal. A dotted identifier (`ident(.*ident)*`), so a namespaced add-on id (`acme.Gauge`) is allowed and an injection is not |
| `cppClass` | yes | Fully qualified class deriving `CustomElement`; a C++ qualified type spelling, checked before it reaches generated code |
| `source` | yes | Project-relative path, inside `ui/`; no traversal, no absolute form, no quote, backslash or newline |
| `props` | no | Typed primitive/vector/resource props |
| `events` | no | Custom event name -> typed payload |
| `input` | no | `pointer`, `wheel`, `key`, `text`, `gamepad`, `pinch`, `rotate` |
| `focusable` | no | Keyboard/focus participation; default `false` |
| `semantics` | no | Static accessibility defaults |
| `shaders` | yes | Manifest shader names; a reverse-DNS id names an add-on shader resolved at compile time (shader-manifest-v1 section 7) |
| `pipeline` | yes | Pipeline state; shader must be in `shaders`; the compiler resolves it into the element's `rhi::PipelineDesc` (the same reference also resolves to the add-on's embedded WGSL module for WebGPU; shader-manifest-v1 section 7) |
| `render` | yes | Composition/format/depth/samples/size cap |
| `test` | no | Unit/headless/golden/snapshot capabilities |
| `platforms` | no | Supported platforms; default all; exclude `webgpu` for Vulkan-only |

Prop types: `bool`, `int`, `float`, `string`, `color`, `vec2`, `vec3`, `vec4`, `mat4`,
`texture`, `buffer`, `node`. No functions, closures, arbitrary objects, or runtime code.

Event payload types: the same scalar/vector types plus arrays of them. Payloads are copied into
the event; no pointers/ownership transfer.

`render.composition`:

- `offscreen` (default) — render into a framework-managed target; composite as a texture.
- `inline` — record into the current frame target at the node viewport with a depth attachment.
  Advanced; see section 7.2.

`render.mode`:

- `onDemand` (default) — render when props/state/layout/input mark the element dirty.
- `continuous` — request frames while visible and active; paused when hidden/occluded/background.

## 4. JSX

```tsx
import { CustomElement } from "tessera";

export function WaterfallPanel() {
  const [selected, setSelected] = useState<number | null>(null);

  return (
    <View className="panel">
      <CustomElement
        element="Waterfall3D"
        style={{ width: 640, height: 360 }}
        props={{ intensity: 0.8, camera: "main", palette: "#4cc9f0" }}
        onPointer={handlePointer}
        onSelect={(event) => setSelected(event.id)}
      />
      <Text>Selected: {selected ?? "none"}</Text>
    </View>
  );
}
```

Rules:

- `element` must be a static string literal matching `ui/elements.json`.
- Props are checked against the manifest schema; no unknown/missing required props.
- Event props are `on` + PascalCase of the manifest event (`select` -> `onSelect`).
- `onPointer`, `onKey`, `onWheel`, `onText`, `onGamepad` are generic input props.
- `CustomElement` is a leaf; use `OverlayHost`/overlay service
  ([`overlays-and-layers-v1.md`](overlays-and-layers-v1.md)) for overlays, and wrap it in
  `View` for layout children.
- Standard `style`/layout/automation props apply; numeric `uiId` is assigned normally.
- No dynamic component types (`<Component is={...}>`), no element expression, no children.
- No arbitrary object props; use typed vectors/matrices/resource refs.

The compiler generates `generated/elements.d.ts` so TypeScript validates element ids, props,
and event payloads at authoring time.

Slice 6 as built: the driver reads the manifest schema, emits `elements.g.hpp`/`.g.cpp`
(`<module>::gen::elements::manifests()`, `register_factories(ElementRegistry&)`) and
`elements.d.ts`, resolves `<CustomElement>` against the manifest, synthesizes
`CustomElement_<id>_<event>` payload records (`vec2/3/4` as `std::array<float, N>`) and the shared
`ElementEvent` generic-input record (`kind`, `x`, `y`, `dx`, `dy`, `partId`, `pointerId`, `button`,
`key`, `text`, `repeat`, `shift`, `ctrl`, `alt`, `meta`), and emits the kind/id metadata. For a
site codegen adds `mount_elements(ElementSceneHost&, const ElementRegistry&,
span<const ElementManifest>, FrameInfo)`, `update_elements`, `unmount_elements` and
`sync_elements`: typed prop bags carry manifest props only (hex color, vectors/matrices, resource
ids), mount resolves the manifest, registers, resizes and installs both sinks, and the sinks
convert payloads to the generated records and call the resolved handler or binding. Dynamic sites use the same entry points: a conditional site parks while hidden and unparks/updates when shown;
a list-template site keeps per-item node/prop/capture fields, follows keyed reuse, parking, revival and teardown (a parked-row guard detaches before eviction),
and dispatches its sink through the live item record. Only a retained inner-list site (`#1191`) stays a named rejection; inline composition and ADR-093 `native=` are out of scope
(`#1393`). The new-project CMake template compiles `elements.g.cpp` and depends on `ui/elements.json`.

## 5. Native API

```cpp
namespace tessera::element {

class CustomElement {
public:
    virtual ~CustomElement() = default;

    virtual Result<void> on_attach(CustomElementContext&) = 0;
    virtual Result<void> on_update(const CustomElementUpdate&) = 0;
    virtual Result<void> on_resize(Extent2D pixel_size) = 0;
    virtual Result<void> on_render(CustomElementRenderContext&) = 0;
    virtual EventResult on_event(const ElementEvent&, CustomEventDispatch&) = 0;
    virtual void on_semantics(SemanticsBuilder&) {}
    virtual void on_detach() = 0;

    virtual CustomElementSnapshot snapshot() const { return {}; }
    virtual bool on_test_command(std::string_view, const TestArgs&) { return false; }
};

} // namespace tessera::element
```

Lifecycle:

1. `on_attach` — create/reuse resources; no drawing; may fail.
2. `on_update` — props/state/layout changes; UI thread; no GPU map/read/block.
3. `on_resize` — pixel target changed; recreate after frames in flight.
4. `on_render` — the offscreen pass's recorder (pre-paint, UI thread in this engine); record commands only, no UI mutation (bridge refuses, counted); `Error` return or throw disables the element.
5. `on_event` — UI thread; local coordinates; may emit custom events/capture/focus.
6. `on_semantics` — provide accessible semantics.
7. `on_detach` — release resources after frames in flight; no leaks.

`on_update`/`on_event` exceptions are caught by the nearest error boundary
([`error-boundaries-v1.md`](error-boundaries-v1.md)); `on_render` must
return an `Error`, not throw. `on_test_command` exists only in debug/headless builds.

### 5.1 Contexts

```cpp
class CustomElementContext {
public:
    rhi::Device& device();
    ElementResourceCache& resources();
    FrameArena& frame_arena();
    const ElementManifest& manifest();
    FrameInfo frame();
};

struct CustomElementUpdate {
    const PropertyBag& props;      // schema-validated
    Extent2D logical_size;
    float scale;
    bool visible;
    bool focused;
    FrameInfo frame;
};

class CustomElementRenderContext {
public:
    rhi::CommandList& commands();
    rhi::TextureView* color();     // offscreen target or frame target
    rhi::TextureView* depth();     // null if no depth
    Rect viewport;                 // logical pixels
    Extent2D pixel_size;
    FrameInfo frame;
    ElementResourceCache& resources();
    void request_render();          // onDemand mode
};
```

- Only the RHI public API is exposed. No Vulkan/WebGPU/OS headers or native handles.
- Resources are created through the cache, not per frame; pipelines are reused.
- `FrameArena` is reset at frame boundaries; no per-frame heap churn after warm-up.
- `FrameInfo` carries monotonic time, frame index, refresh, scale; deterministic in tests.

## 6. Low-level rendering API

Custom elements may use:

- `rhi::Device`, `CommandList`, `Pipeline`, `Buffer`, `Texture`, `TextureView`,
  `RenderTarget`, `Sampler`, `BindGroup`.
- Render passes with color/depth, viewport/scissor, pipeline/bind group, vertex/index buffers.
- `draw`, `draw_indexed`, instanced draws; compute dispatch if the backend supports it (which backends do is not specified; see section 14).
- Transient frame data via `FrameArena`; persistent resources via `ElementResourceCache`.

Rules:

- No raw backend API, no `vkCmd*`, no `wgpu*`, no OS window/surface handles.
- No runtime shader compilation; shaders are manifest entries built offline. An add-on reference is resolved into `ElementManifest::shader_pipeline` (id + SPIR-V words + packed layout, plus the embedded WGSL module and entry points for WebGPU) and `element::pipeline_desc` builds the one `rhi::PipelineDesc` both lanes use: Vulkan consumes the SPIR-V words, WebGPU resolves the id through `webgpu::ShaderRegistry` after the Wasm host registers the resolved program (or the add-on-wide generated table). An element that supports WebGPU must reference a shader with `sources.webgpu` (`TESSERA_ELEMENT_SHADER_WGSL_MISSING` otherwise).
- No pipeline creation in `on_render` steady state; create/reuse in `on_attach`/on-demand with
  the cache.
- No blocking waits/maps/readbacks in `on_render`; uploads are scheduled, not synchronous.
- No hidden global state; all renderer state is per instance or shared cache data.
- No throwing across render-thread/ABI boundaries; return `Error`.

## 7. Composition and 3D

### 7.1 Offscreen (default)

- Framework creates/reuses a color target (and depth if declared) sized to the node's logical
  bounds × scale, capped by `maxPixelSize`.
- `on_render` receives the target view and viewport; the result is composited into the 2D scene
  as a texture at the node's paint position.
- Preserves clipping/order/isolation; supports transparent 3D over 2D.
- Cost: target memory/resolve/copy; target is cached and retired after frames in flight.
- Resize recreates the target; old target retires after in-flight frames.

Slice 5 as built (offscreen only; inline of §7.2 later): `ElementSceneHost` is the
`paint::NodePaintHook` and renders in `render_tick` (pre-paint, UI thread; `continuous` re-renders
every tick while visible, stops hidden/parked). Targets are framework-owned (`rgba8_unorm` color,
D32 depth iff the manifest asks depth test/write or names `d32_float`, samples 1; `inline`,
`samples != 1|4` and other formats refuse at registration); a replaced target dies after its own
synchronous `submit()`. `request_render()` re-arms onDemand; paint composites one `draw_texture`
quad and a deterministic 2x2 magenta/black checker on any failure. Reentrancy: `update`/`resize`/
`detach` from inside `on_render` refuse with `TESSERA_ELEMENT_RENDER_REENTRANT` (counted);
`request_render` is the safe exception. `on_render` inherits the UI thread (paint is synchronous).

### 7.2 Inline (advanced)

- `on_render` records into the current frame target at the node viewport/scissor; a depth
  attachment is provided and cleared.
- Requires: opaque rect, leaf element, no 2D children inside, clip = node rect, no nested inline
  elements, depth clear at start, no blending with prior 3D depth.
- Use for full-bleed 3D/game views; use offscreen for panels with 2D behind/above.
- Renderer preserves painter order: earlier 2D, inline pass, later 2D. Later 2D does not depth
  test; do not draw 2D geometry that should be occluded by 3D.

### 7.3 3D state

- Camera/projection are element props or internal state; matrices are `mat4`.
- Depth format/default compare/cull/blend are declared in `pipeline`; no implicit state.
- MSAA is opt-in via `render.samples`; resolve is RHI-owned.
- Color space/format is explicit (`rgba8_unorm` baseline); HDR/sRGB is capability-gated (the capability set and how it is queried are not specified).
- `continuous` mode is for animation; pause when hidden/occluded/backgrounded.
- `onDemand` is the default; call `request_render()` after internal state changes.

## 8. Input handler

`CustomElement` participates in the normal input pipeline; it does not receive raw OS messages.

```cpp
struct ElementEvent {
    input::InputEvent event;   // normalized pointer/wheel/key/text/gamepad
    float local_x, local_y;    // element-local logical pixels
    std::uint32_t part_id;     // 0 = element; optional hit-test part
};

enum class EventResult { Ignored, Handled, HandledAndStop };

struct CustomEventDispatch {
    void emit(std::string_view name, const EventPayload&);
    void capture_pointer(std::uint32_t pointer_id);
    void release_pointer(std::uint32_t pointer_id);
    void request_focus();
    void prevent_default();
    void stop_propagation();
};
```

Rules:

- Hit testing uses node bounds first; the element may refine with
  `hit_test_part(local_x, local_y) -> uint32_t` for 3D picking/sub-targets.
- Capture/target/bubble still apply; `HandledAndStop` stops propagation.
- Pointer capture/focus use the same runtime state as built-in nodes.
- Keyboard/text/IME only when focused; wheel/gamepad per declared `input`.
- Custom events (`select`, `hover`, `cameraChanged`, ...) are typed by the manifest and
  dispatched to generated JSX bindings; payloads are copied, not owned by the element.
- No global event bus; no direct access to JSX state; no blocking in `on_event`.
- Input scripts in headless tests use `uiId` (+ optional `partId`) and the same path.

Slice 3 as built (scene input routing): `element::ElementSceneHost` installs one scene binding
per forwarded event type the manifest declares input for, mirroring `ui::canvas::CanvasHost` (the
binding context is a heap token per entry, identity-stable across entry-vector growth; detach -
explicit, id-change re-attach, and host destruction - removes exactly the installed contexts,
context-checked, never a user binding). The binding table fills the node's shared
`kMaxEventBindings` (8) cap exactly, in install-priority order, so cap pressure starves the tail
first and the pointer stream - the primary contract - survives:

| Priority | Scene event | Manifest `input` |
|---|---|---|
| 1 | `PointerDown` | `pointer` |
| 2 | `PointerMove` | `pointer` |
| 3 | `PointerUp` | `pointer` |
| 4 | `PointerCancel` | `pointer` |
| 5 | `Wheel` | `wheel` |
| 6 | `Pinch` | `pinch` |
| 7 | `Rotate` | `rotate` |
| 8 | `KeyDown` | `key` |
| 9 | `Text` | `text` |
| 10 | `KeyUp` | `key` |

The table is longer than the cap of 8, so a manifest declaring every kind loses its last rows.
**Pinch and rotate (issue #1861)** reach `on_gesture(const ElementGestureEvent&, ...)` (default:
`Ignored`), not `on_event`: kind, phase, element-local midpoint, velocity, cumulative `scale` and
`rotation` (radians), pointer kind, part id and frame. They need the gesture pipeline, and
`touch-action` without `pinch-zoom` delivers nothing. `prevent_default` keeps an ancestor zoomable
`Scroll` still; `HandledAndStop` claims the gesture. No JSX prop mirrors them
(`custom_element_gesture`).

Named slice-3 limitations, not silent gaps: **composition/EditText install no rows** (they share
the `text` kind's focus gate and normalized rebuild, so a later slice adds them without new
machinery; today an element declaring `text` receives committed `Text` only); **gamepad installs
nothing** (the normalized input vocabulary has no gamepad event yet - a `gamepad` declaration is
accepted and inert); and a richly-declared manifest on a node whose table already carries user
bindings degrades per-row (`input_installed(node)` reports how much landed; registration still
succeeds, exactly like canvas paint).

The thunk receives the binding's node-space copy (pointer coordinates already element-local via
`run_bindings_in_node_space` - verified against the canvas precedent; wheel bindings receive
scene coordinates, so the bridge maps them itself, inverse world transform with a world-bounds
fallback when singular) and builds `ElementEvent{event = normalized input rebuilt from the scene
event (borrowed text copied into the bounded buffer), local_x/y, part_id =
host.hit_test_part(local_x, local_y), frame}`. A `hit_test_part` error (disabled element) is an
Ignored delivery: nothing forwards, nothing stops. **Frame source:** the entry remembers the
`FrameInfo` of its last successful `update` (register counts) and forwarded events carry it - the
bridge owns no clock, so an event between updates sees the last update's facts (deterministic;
`frame_info(node)` reads it back). Keyboard/text/IME are focus-gated in the thunk as well as by
the router (`:focus` bit): an unfocused element node receives no key/text even on a direct scene
dispatch. A parked element receives nothing although its bindings stay installed (the
`ElementHost` park suppression); a disabled or throwing element likewise delivers nothing and
changes no propagation.

`HandledAndStop` sets the event copy's mutable `stopped` (ADR-100), carried back for
pointer types; for wheel it ends the bubble observably. `Handled`/`Ignored` change nothing. **`prevent_default` outcome:** the recorder's flag is
written back onto the event copy (the #1327 adapter pattern), so Tab traversal and wheel scroll
see it through the real dispatch; also recorded per entry (`last_default_prevented(node)`).

Recorder requests wire to the borrowed `InputRouter` (installed via `set_input_router`, borrowed
like the router's host services - clear it, or destroy the bridge, before the router dies):
`capture_pointer` -> `set_pointer_capture`, `release_pointer` -> `release_pointer_capture`,
`request_focus` -> `FocusManager::request_focus` (registration also stamps the node's focusable
flag from the manifest, so pointer focus and Tab order can reach it). Requests apply
synchronously in the thunk, after `on_event` returns and before propagation continues, so the
*next* event already routes under the new capture. Without a router - or when the router's
bounded capture map (8 pointers) refuses a new entry - requests queue on the entry
(`pending_captures(node)` / `pending_focus_requested(node)`, bounded, deduplicated) and flush at
the next forwarded event once a router exists and the map has room; detach drops the queue.
Requests from a parked/disabled element never happen (`on_event` never ran).

Typed custom events out: after `dispatch_event` returns, the bridge validates each emission
against `manifest.events` (unknown name, wrong field count/kind, back-to-front array matching)
and **drops the invalid emission whole, counting it** (`dropped_events(node)`); a drop never
disables the element. Valid events deliver synchronously in emission order to the host-installed
sink (the shape slice 6's generated bindings will call). With no sink installed, every emission counts as dropped. A sink that detaches its own
node mid-delivery is safe: delivery stops and the detach completes at
`complete_pending_detaches()` (structural — completing it inside the live loop would invalidate
the binding table).

## 9. Reuse and lifecycle

- Elements are reusable deterministic components: multiple instances, keys, props/state,
  mount/update/unmount, snapshots.
- The manifest id is unique; the generated registry constructs one instance per node.
- No singleton or static mutable state. Shared pipelines/textures/meshes live in the resource
  cache with refcounts/budgets.
- App state lives in JSX props/state and returns through typed custom events; element-local
  renderer state (camera, hover) must be snapshot-testable.
- Keyed lists preserve element identity; a different `element` id never reuses an instance.
- Lifecycle is child-first on unmount; GPU resources retire after frames in flight.
- An element must be usable in different screens/routes without global initialization order
  assumptions.

Slice 2 as built (scene ownership): `element::ElementSceneHost` (`tessera_element_scene`, beside
`tessera_element` so the CPU core stays scene-free) owns one entry per hosted node, keyed by node
identity like `ui::canvas::CanvasHost`; the node stores nothing (no `NodeParts` slot). Registration
stamps the node's kind to the builtin `CustomElement` - the manifest id (`Gauge`, `acme.Gauge`) is
not a kind name and lives in the entry/snapshot, not in the bounded kind table. `update` forwards
the border-box logical size, the frame scale, `rendered()` visibility and the `:focus` bit;
`resize` forwards logical x scale only when the pixel extent changed (zero is legal). Every route
(register, update, resize, detach) marks the node paint+render dirty through one choke point.
Keyed identity: the same manifest id on a node is an `update`; a different id detaches the old
instance exactly once and attaches a new one, never reusing it. **Detach contract:** the scene has
no node-death hook (the structure journal carries node ids, which may repeat across scenes), so
the mounting code must `detach(node)` before the node is destroyed or removed from the tree -
`detach` then runs `on_detach` exactly once and is idempotent. Destroying the host first is the
safe whole-scene teardown route (every element detaches without touching a node). Parked elements
suppress update/resize; a disabled element answers with the host's named codes (never throws).

## 10. Accessibility

- `semantics` in the manifest provides defaults (role, name, value, description).
- `on_semantics(SemanticsBuilder&)` can update value/state/actions/children.
- A 3D element must expose a meaningful fallback: name, description, keyboard actions, and
  focus; do not ship a canvas-only interaction with no semantics.
- Custom element semantics participate in the normal semantics tree, focus order, and actions.
- Semantics snapshots are test artifacts; no raw GPU state.

Slice 4 as built (the a11y tree, never the reverse): `ElementHost::semantics` seeds from the manifest
defaults, then runs `on_semantics` (edit in place; the base fills empties). The bridge answers
`semantics_for` and hands the builder a `NodeSemantics` source of borrowed views (valid during the
`build_a11y_tree` call only). Precedence, first match wins:

| Field | Order |
|---|---|
| role | explicit author `node.role()` > element role > schema-implied role > generic |
| name | `aria-label`/`aria-labelledby` > painted text/placeholder > element name > node `element_id` |
| value | painted text / `aria-valuetext`/`aria-valuenow` (by role) > element value |
| description | `aria-description`/`aria-describedby` > element description |

An unknown element role degrades to generic (the `role_from_string` rule); `presentation`/`none`
from the element is decorative like any author one (an element is a leaf, so no subtree question
arises). Oversized element strings truncate and count in `BuildStats` like author text. Element
actions/states are NOT carried yet - only the role plus the node's focusable flag (stamped at
registration) participate, through the existing `actions_for`/`states_for`. Adding element-declared
actions needs the `a11y::Action` enum mapping decision; named deferral.

Disabled/parked/detached answer: parked runs the hook (only update/resize/event are suppressed). A
disabled element (any earlier failure, or a throwing hook - which disables it with `_EXCEPTION`)
answers the manifest seeds WITHOUT the hook again. A detached entry reads as a plain node; a throwing
hook reads the same for that one build, then the seeds. Caller wiring is unchanged: whatever builds
the tree binds the source it owns; the a11y layer never links the element library.

## 11. Fast and headless testing

### 11.1 Unit/fast

- Instantiate the element with a fake context (`element::testing::FakeContext`); no window/GPU.
- Call `on_update`/`on_event`/`on_test_command`; assert `snapshot()` and emitted custom events.
- `on_render` can be skipped or recorded by a fake command list.

### 11.2 Structural headless

- Null RHI records passes/pipelines/draws; no pixels.
- Snapshot includes element id, state, draw counts, pipeline names, vertex/index counts, metrics.
- Assert custom state and event payloads; no GPU required.

### 11.3 Golden

- Software/lavapipe; shaders compiled offline; offscreen target; fixed time/assets/input.
- Compare image + structural report; update only reviewed goldens.
- `continuous` elements use a fixed frame script; no wall clock.

### 11.4 GPU smoke

- Real device; render, submit, readback validation; no baseline updates.
- Device-loss/validation paths tested here.

### 11.5 Test hooks

```json
{ "action": "custom", "uiId": "987654321098765432", "command": "set_camera", "args": { "yaw": 1.2 } }
{ "action": "assertCustom", "uiId": "987654321098765432", "path": "state.camera.yaw", "equals": 1.2 }
{ "action": "assertCustom", "uiId": "987654321098765432", "path": "last_event", "equals": "select" }
```

- `on_test_command` is debug/headless-only; compiled out of release.
- `snapshot` fields: element id, `part_id`, state key/values, draw stats, metrics, last event.
- Trace spans: `element.attach`, `element.update`, `element.event`, `element.render`,
  `element.detach`; carry `uiId`/`componentId`/`nodeId`.

Slice 4 as built: `ElementSceneHost::test_command` routes `custom` (no entry `...NO_ELEMENT`; parked
runs; disabled `_DISABLED`; bool propagates); `snapshot` carries element id, lifecycle, `part_id`,
error, last event, and element `state.camera.yaw`-style fields. `engine_host_custom.cpp` adds wire
`custom`/`customSnapshot`, script `custom`/`assertCustom`, and `Config::elements`; `assertCustom`
resolves full flat keys first, then dotted members / array indices, comparing numbers numerically;
the snapshot has `element_id`, `lifecycle`, `part_id`, `error`, `last_event`, plus each field by
name (scalars typed; vectors as number arrays). Release gating: CMake option `TESSERA_ENABLE_ELEMENT_TEST_HOOKS` (default OFF) compiles `on_test_command` out;
`ElementHost::test_command` answers `TESSERA_ELEMENT_TEST_HOOKS_DISABLED` (suite
`custom_element_test_hooks_off`); dev/CI ON, `release` OFF; `ElementHost` records
`element.attach`/`.update`/`.event`/`.detach` RAII spans and `ui::perf` counters; `element.render`
is `ElementHost::render` (slice 5); no args map, so spans carry the frame index only (named gap).

## 12. Security and failure

- Custom elements are trusted native app code compiled into the binary; no untrusted native
  loading and no JS execution.
- `ui/elements.json` is untrusted project input: validate ids, paths, class names, prop/event
  schemas, shader refs, formats, sizes; reject traversal/unknown values.
- Shaders are build-time compiled and reflected against the manifest; no runtime shader source.
- Resource creation validates dimensions/formats/ranges; enforce budgets and caps.
- `on_render` returns `Error`; renderer logs, disables the element, and shows a deterministic
  fallback (its appearance, and the cases where none is possible, are not specified). No throw across threads/ABI.
- Device loss: detach, release, recreate; no crash; diagnostic. `on_update`/`on_event`
  exceptions are caught by the nearest error boundary.
- No file/network/OS calls in render; test hooks are not shipped in release.
- No secrets/PII in snapshots/traces/goldens.

## 13. Tests

- Manifest validation: unknown id/prop/event/shader (`TESSERA_ELEMENT_SHADER_*` for add-on references), duplicate, traversal, bad formats.
- JSX typing/lowering: literal element, props/events, no children, no dynamic element.
- Generation: deterministic registry/typings; compile-time factory; no dynamic loading.
- Lifecycle: attach/update/resize/render/event/detach order; keyed reuse; no leaks; generated dynamic sites (`codegen_custom_element_dynamic`).
- Input: local coords, hit parts, capture, focus, custom events, stop propagation.
- Low-level API: no raw backend headers; pipeline/shader validation; no per-frame creation.
- 3D: offscreen/inline constraints; depth/cull/format; resize/retire; visibility/continuous.
- Accessibility: semantics snapshot/actions/fallback.
- Headless: structural/golden/GPU smoke; custom commands/asserts; determinism.
- Failure: attach/render errors, device loss, boundary catching, fallback.
- Security: path traversal, oversized props/payloads, shader manifest mismatch.

## 14. Open questions

- Inline 3D + 2D depth/order edge cases; overlays above inline use `OverlayHost`; 2D content
  inside inline remains unsupported.
- Indirect draw/compute/ray-tracing scope and capability gates.
- MSAA sample counts/resolve policy on software/lavapipe.
- Raw backend escape hatch for advanced apps (currently forbidden).
- Shader variants/specialization constants and hot reload in dev.
- Part-id stability and automation manifest for sub-targets.
- Custom element state ownership vs JSX props/state; snapshot serialization format.
- WebGPU parity for custom 3D shaders and capabilities.
- Multi-window/multi-display rendering and shared resources. **Decided for the device half**
  (issue #228, [multi-window.md](../design/multi-window.md)): one `rhi::Device`, one renderer, one
  glyph atlas and one pipeline set are shared by every window in a `WindowDevice` group, and a
  custom element draws through that shared device rather than creating one. What is still open is
  the *display* half: whether a custom pass may target a specific monitor's swapchain.
- GPU timing/audit metrics for custom passes.

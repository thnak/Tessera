# Stage: system design for a tiered 3D scene component

Status: design for [ADR-126](../../decisions/ADR-126-stage-3d-scene-component.md) (Proposed). Nothing in this note is
implemented. Figures marked **target** are design targets to be confirmed by the benchmarks of the slices in section 15, not
measurements. The decision, the three.js mapping table and the owner questions are in the ADR; this note carries the system
design.

Terms: a **Stage** is one 3D scene in a 2D box; a **tier** is a Stage fidelity level 0 to 3 (not the ISA tier of
[ADR-119](../../decisions/ADR-119-platform-and-hardware-capabilities.md)); a **handle** is a generation-checked index;
**SoA** is structure of arrays; **AABB** is an axis-aligned bounding box; **PBR** is physically based rendering; **IBL** is
image-based lighting; **MSAA** is multisample anti-aliasing; the **RHI** is the render hardware interface
([gpu/rhi.md](gpu/rhi.md)); a **golden** is a deterministic reference image
([ADR-009](../../decisions/ADR-009-deterministic-headless-golden-tests.md)).

## 1. Goals, non-goals and the relation to Viewer3D

Goals: a general scene component with a three.js-like vocabulary and a declarative TSX surface; the same source on every
device through tiers; static scenes cost nothing; every cost bounded by data so a generative UI can host it; features and
performance that can grow without rewriting the scene model.

Non-goals: a game engine (physics, scripting, audio, networking), a runtime shader language, VR, a scene editor, a second GPU
abstraction. Physics and game logic are the developer class in C++ ([ADR-040](../../decisions/ADR-040-generated-base-and-developer-class.md)).

**Viewer3D stays separate** ([ADR-099](../../decisions/ADR-099-gltf-3d-viewer-and-rhi-3d-extension.md), [viewer3d.md](viewer3d.md)):
one model, a fixed rig, an orbit camera. Stage reuses what ADR-099 builds and does not contradict it:

| Shared (a low-level library, working name `scene3d`) | Viewer3D only | Stage only |
|---|---|---|
| orbit camera math (`camera.hpp`, slice 0 of ADR-099), pick ray and ray tests | `Viewer3DSurface`, `Viewer3DHost`, the fixed light rig, model framing | the retained scene, the element catalog and lowering, tiers, frame expressions, lights, instancing, post |
| cgltf loader, `gltf_validate`, the CPU `Model`, hostile-file limits | the single-model budget (128 MiB default) | per-Stage and global budgets, shared caches |
| RHI 1.27 types and the 3D pass helpers (depth target, indexed draw, PBR-lite shaders) | | clustered lights, shadows, post (later RHI steps) |
| target sizing and retirement rules of the offscreen pool | | target pool shared by many Stages |

The two never import each other's scene objects; a change to one's public API does not touch the other.

## 2. Scene representation

### 2.1 Retained graph, stable handles, flat storage

A Stage owns a **`StageScene`**, a retained scene, not part of the 2D `ui::Node` graph and invisible to layout, style and
the 2D dirty passes. Objects are named by a **`Handle`**: a 32-bit value of 20 bits of index and 12 bits of generation
(1,048,576 objects per scene is above every budget; a stale handle fails the generation check and is rejected, never
dereferenced). Handles are what the compiled code, the evaluator, picking results and the developer class exchange.

Storage is structure of arrays, grouped by access pattern in 64-byte lines (the rule of
[node-cache-line-groups.md](node-cache-line-groups.md)): a pass reads only the arrays it needs.

| Array (indexed by object slot) | Contents | Bytes per object | Read by |
|---|---|---|---|
| hierarchy | parent index, first child, next sibling, depth | 16 | transform pass |
| local transform | position (3 floats), rotation quaternion (4), scale (3) | 40 (pad to 48) | transform pass |
| world transform | 3x4 matrix of floats | 48 | culling submit, picking |
| bounds | world AABB (6 floats) | 24 | culling, picking broad phase |
| draw ref | geometry id, material id, instance range, layer mask | 16 | submit |
| flags and dirty | visible, static, kind, dirty bits per domain | 4 | every pass |

Per-kind side tables hold what only some objects have (light parameters, camera, instance array, model root). The slot
array is kept **sorted by depth** within a parent chain (a structural change re-sorts only the affected subtree), so the
world transform pass is one linear sweep where each parent is computed before its children and writes are sequential.
A free list recycles slots; removal bumps the generation. No pointer into storage escapes a pass.

### 2.2 Dirty domains

Six domains, each a bit per object plus a scene-level summary so an unchanged scene is one comparison:

| Domain | Raised by | Work it triggers |
|---|---|---|
| structure | create, remove, reparent | re-sort subtree, rebuild draw lists, bounds of ancestors |
| transform | position, rotation, scale, parent move, frame expression | world transform sweep of the subtree, bounds update, picking BVH refit |
| material | material field or map | material record upload (one storage buffer row), draw sort keys |
| geometry | geometry replaced or finished loading | bounds, draw ref |
| light and environment | light field, environment, fog | light list, shadow set, IBL |
| camera and target | camera, size, tier change | projection, target recreate, full re-record |

A frame with no raised domain records nothing and submits nothing (zero presents). A transform write on an object marks only
its subtree; a material write touches one record and no transform work. The scene summary also answers "does this Stage need
a continuous clock" (any clock-dependent expression or running animation) so pacing never polls.

### 2.3 Relation to the 2D scene graph and layout

The Stage element is **one** 2D node of role "native surface" ([native-render-surfaces.md](native-render-surfaces.md)): a box
sized by layout like any element (CSS width, height, aspect ratio, flex item). Its 3D children are not nodes of that graph,
so a scene of 10,000 objects adds one node to layout, style and hit-test. The Stage owns an off-screen target sized to the box
in physical pixels times the display scale, capped by `maxPixelSize` (default 2048 on the long side, as ADR-099), and the 2D paint
slot draws one quad sampling it, like an offscreen layer ([gpu/offscreen-layers.md](gpu/offscreen-layers.md)). Clipping,
rounded corners, opacity and ordering with later 2D siblings are therefore the layer rules, unchanged. When the target is
re-rendered the node is marked paint and render dirty, so damage is the box and the redraw plan scissors it
([ADR-083](../../decisions/ADR-083-persistent-frame-target.md)); when other 2D regions are damaged, the retained target is
re-sampled and the 3D pass does not run.

## 3. Element model and compilation

### 3.1 Elements and the catalog

3D elements form a closed catalog in `ui/stage_elements.json`: element id, typed props with defaults and ranges, allowed
children, the tier at which each prop becomes effective, and the cost class used by budgets (for example "triangles from
geometry"). The catalog has an integer version; adding an element or prop is additive; the front end and the sandbox validate
against it. Prop value types: number, vec2, vec3, vec4, quaternion, color (parsed with the existing color parser, stored as
linear float RGBA), enum, asset id, handler, expression. Element names are static identifiers (ADR-120), so the compiler knows the
whole element set of a Stage at build time, apart from conditionals and keyed lists.

### 3.2 IR: two additive kinds

The IR spec ([ir-v1.md](../specs/ir-v1.md)) lists closed node kinds, with `CustomElement` a leaf. Stage adds, at the next IR
minor version, with a `requires` entry so an older consumer refuses cleanly:

| Kind | Meaning | Rules |
|---|---|---|
| `Stage` | a leaf of the 2D tree that owns a 3D subtree | props: `alt` (required), `description`, `minTier`, `maxTier`, `preferredTier`, `poster`, `camera`, `background`, `budget`, `controls`, event handlers; children are `Stage3D` nodes only |
| `Stage3D` | one 3D element | `element` is a catalog id; typed props; children are `Stage3D`, or the existing `Conditional`, `For` and `Slot` control nodes whose bodies are `Stage3D` |

Reused unchanged: expressions, state cells, keyed lists, slots, conditionals, handlers. Considered and rejected: encoding the
scene as a `CustomElement` blob (no fine updates, no per-element budget, no evaluator parity) and scene nodes as `View`
kinds (leaks 3D into layout and style).

### 3.3 One scene runtime for compiled code and the evaluator

Both back ends drive the same **command API** of `StageScene`, all by handle:

```text
create(kind, parent, index) -> Handle      set(handle, field_id, value)      reparent(handle, parent, index)
remove(handle)                              bind_expr(handle, field_id, program)   set_tier_gate(handle, min, max)
```

Generated C++ builds the static structure once at mount (a flat table of creates, then bound slots), and a state change
runs only the generated setter for the slots that depend on it, the same compiler-node-state technique as the 2D path
([compiler-node-state.md](compiler-node-state.md)). The evaluator (genui, Studio preview, Wasm preview) walks the IR and
issues the same commands, so the differential property of the IR spec ("compiled and evaluated agree") reduces to comparing
**scene dumps** (a canonical text of objects, fields and handles), which is the parity test of section 14. The command API is
also what the developer class's `StageHandle` uses.

### 3.4 State bindings and keyed lists

A prop that reads state or props is a **bound slot**: the compiler emits the dependency list, so an update touches exactly
the dependent fields. A `{items.map(...)}` over `Stage3D` children uses the keyed machinery: keys map to handles, an insert
creates, a removal removes, a reorder reparents; stable keys keep handles stable, so picking results and animation state
survive. Lists are capped by the budget node count; the 2D virtual list machinery is not used (a Stage list is not
windowed; use `<Instances>` for thousands of repeated objects).

### 3.5 Handlers

Pointer handlers on `Mesh` and `Group` use the ordinary handler language and, for promise-style forms, the lifetime rules of
[ADR-124](../../decisions/ADR-124-promise-style-handler-apis.md): a handler is owned by its component, runs at a frame boundary
and is cancelled with the Stage when it unmounts or goes dormant. A handler never receives a pointer into scene storage, only a
payload value (name, point, normal, distance, uv).

## 4. Frame expressions and the clock

Time is the only per-frame input the scene needs in the declarative model; it enters as a signal.

- `useStageClock()` returns a **clock signal** valid inside the component that renders a `Stage`: `elapsed` (seconds of
  scene time), `delta` (the fixed step), `frame` (a counter). It is a typed value, not a callback and not a subscription the
  author manages. Scene time advances on the **fixed step** of the runtime loop ([ADR-019](../../decisions/ADR-019-power-aware-runtime.md),
  fixed-step accumulator), so a replay with the same inputs yields the same scene.
- A **frame expression** is a prop whose expression reads the clock. The compiler lowers it to a small program (a stack of
  numeric ops) stored with the slot, and the Stage evaluates all active programs once per fixed step in slot order.

Grammar of a frame expression (anything else is the diagnostic `TESSERA_STAGE_FRAME_EXPR` naming the construct):

| Allowed | Not allowed |
|---|---|
| number and vector literals, the clock fields, bound props, state reads, other expression-bound values by name | function definitions, closures, calls to user functions |
| `+` `-` `*` `/` `%`, comparisons, ternary, `&&` `\|\|` on booleans | assignments, state writes, side effects, allocation of arrays or objects beyond a vec literal |
| `Math.sin cos tan abs min max clamp floor ceil sqrt pow mix smoothstep` and `mod` | loops, recursion, string operations, `Date`, `Math.random` (use the seeded `rand(i)` of the scene) |

**Cost model.** A program has at most 64 operations (a compile error above). The per-step budget of a Stage is a number of
operations (**target**: 4,096 at Tier 1, 16,384 at Tier 2, 65,536 at Tier 3, lowered by the generative UI grant). Evaluation is
a tight loop over a contiguous program array, no allocation. An over-budget Stage evaluates programs in slot order until the
budget ends, leaves the rest at their last value for this step and raises a diagnostic counter (deterministic, not random
shedding). Results are written through the same `set` path, so only changed transforms raise the transform domain. A Stage with
at least one active program is "clock driven": it needs a continuous frame at the tier's cap while visible (section 8);
under reduced motion the clock is frozen at zero and the Stage is static.

Stateful or event-driven animation uses the existing declarative tools, which write the same slots: `useAnimatedValue`,
transition and `@keyframes`-style tracks on props, springs, all clamped by the reduced-motion rule of the animation runtime.
Anything needing memory between frames (physics, steering) lives in the developer class and writes through `StageHandle`.

## 5. Render pipeline and frame graph

One `StageRenderer` per device records, per dirty Stage, a small **frame graph** of passes into that Stage's target. The graph
is a fixed list per tier (no general graph compiler): each pass declares reads and writes so barriers and transient
resources are derived, and the tier decides which passes exist.

```text
[shadow maps (T3)] -> [depth prepass (optional)] -> opaque -> [sky/background] -> transparent -> [post chain (T3)] -> resolve
         every dirty Stage's passes are recorded before the window pass; the 2D scene then samples the resolved target
```

| Pass | Tier | Notes |
|---|---|---|
| shadow | 3 | depth-only into depth targets (needs sampled depth, section 13); one directional with 2 cascades and up to 2 spots (**target**) |
| depth prepass | 2 and 3, optional | enabled per Stage when the previous frame's overdraw estimate (submitted pixels over target pixels, from counters) exceeds 2.5; always on for clustered lighting |
| opaque | 1 to 3 | sorted by pipeline, then material, then geometry (a 64-bit sort key radix-sorted into a preallocated array), front to back inside equal keys |
| background | 1 to 3 | clear color, gradient or environment sky, drawn as a fullscreen triangle after opaque with depth test on |
| transparent | 1 to 3 | back to front by view-space distance of the object center, depth test on and write off (ADR-099's rule); no order-independent transparency in V1 |
| post | 3 | tonemap, bloom, vignette, FXAA over a half-float target; tonemap alone is folded into the material shader at Tier 1 and 2 |
| resolve | 2 and 3 | MSAA 4x resolve of color; depth is transient and not stored (ADR-099 decision 5) |

**Lighting choice per tier.** Tier 1: forward with one directional light, a hemisphere or ambient term and up to two point lights in
the fragment shader. Tier 2: forward with up to 8 lights from a light storage buffer (a loop bounded by a push constant). Tier 3:
clustered forward (froxel grid built by a compute pass, up to 128 lights) when compute is available, else forward with 16 lights.
**Deferred shading is rejected**: it fights MSAA, forces transparency into a second path and costs bandwidth on tiled GPUs
([ADR-126](../../decisions/ADR-126-stage-3d-scene-component.md) alternatives). One uber shader per tier family is compiled
offline by `glslc` with specialization by define into a small fixed permutation set (unlit, lambert, standard; normal map on or
off; alpha mask on or off; instancing on or off); no runtime shader compilation. The PBR-lite model is that of ADR-099.

**Batching and instancing.** Per-draw data is push constants (object index, material index); frame data, the object world
array, the material table and the light list are storage buffers (ADR-099: no new uniform-buffer binding). The world array is
uploaded as one sequential copy of the dirty range. `<Instances>` draws one geometry with an instance range, transforms read from
the object array by instance index. Draw call merging by material is a load-time option for glTF models (merge static children
sharing a material into one buffer), off for objects the author names or animates.

**Culling** reads only the AABB and flags arrays. V1: **frustum culling** of world AABBs (six planes, the portable loop and the
ADR-119 SIMD tiers returning identical visibility, tested against a brute-force reference). Next: **hierarchical** culling,
testing a group's bounds first and skipping the subtree (groups keep a merged AABB refit with the transform domain). Later:
**occlusion** with a conservative Hi-Z built by a compute pass of the previous frame's depth (needs sampled depth) or a CPU
occluder list for static scenes. LOD (`<Lod>`) and small-object culling (projected size under a pixel threshold) are
per-draw tests in the same pass.

**Render scale and target.** Target size is the box times the display scale capped by `maxPixelSize`; Tier 1 additionally scales by
0.75 (**target**) when the box exceeds 1280 pixels on the long side. MSAA at Tier 2 and 3 is 4x when the target is at most
2048 on the long side and the budget allows, else off (the ADR-099 rule); a lost MSAA falls back to FXAA at Tier 3.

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
([platform-caps-v1](../specs/platform-caps-v1.md)), computed at mount and on device or window-monitor change, never in the
frame path:

| Registry fact | Effect |
|---|---|
| GPU class none or software | Tier 0 |
| virtual | cap Tier 1 |
| integrated | Tier 1; Tier 2 when memory class is mid or high and the device reports the Tier 2 capabilities |
| discrete | Tier 3 when the Tier 3 capabilities are present, else 2 |
| memory class low | cap Tier 1 |
| device capability flags (`Draw3dCapabilities` and the Stage extension) | a tier needs all of its capabilities; the capability, never the backend name, is the authority |
| memory pressure level high | demote one tier and release caches ([memory-pressure.md](memory-pressure.md)) |
| platform Wasm (WebGPU) | cap Tier 2 until the preview budget is re-measured |
| power saver state ([ADR-019](../../decisions/ADR-019-power-aware-runtime.md)) | frame cap halves; tier unchanged |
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
the CPU scene. The CPU projection keeps zero GPU memory and is what headless runs and software-GPU machines see by default.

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
device's reported heap budget, [heap_budget.hpp](../../include/tessera/rendering/rhi/heap_budget.hpp), RHI 1.23). All GPU
objects are charged to the existing RHI memory categories (`Model3D` from ADR-099 for geometry and textures, the render-target
category for targets), and a finer **Stage ledger** is kept in diagnostics: geometry, texture, target, shadow, post, staging,
instance data. No new RHI enum is needed for accounting. A request over budget is refused with a typed error; before refusing,
the order of section 6.5 applies. A shared cache entry is charged once and attributed to every Stage that references it in the
ledger (reported as shared bytes).

### 7.3 Streaming and eviction

- **Loading is asynchronous.** Asset bytes arrive through the asset bundle or the networking module under the host grant, then
  parsing, validation and image decoding run as tasks on the async runtime ([async.md](async.md)) with a cancellation token owned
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

## 8. Power, pacing and dormancy

- **Render on demand.** The Stage records only when a domain is dirty (section 2.2). The runtime loop's pacer
  ([ADR-019](../../decisions/ADR-019-power-aware-runtime.md)) sleeps otherwise; a static Stage in a static page produces zero
  presents, asserted by a test with the manual clock.
- **Clock-driven Stages** request frames at the tier cap only while visible. The window runs one pacer, and a **window-wide
  cap** limits continuously animating Stages (default 2, the largest visible area first); the rest render at half rate, then
  at a quarter, so ten animated Stages do not take ten times the GPU.
- **Off-screen.** A Stage in a parked subtree or outside the dormancy margin ([ADR-087](../../decisions/ADR-087-dormant-subtrees-and-windowing.md))
  records nothing and its clock does not advance. After a grace period the target and unshared transient resources are released
  (section 7.3). On wake the Stage renders one frame **before** it is shown to avoid a stale or blank flash, or shows its poster
  during that frame if budget forbids; the dormancy-visible state is an explicit signal, not polling.
- **Hidden or minimized windows** pause the clock and the pacing request.
- **Power.** Battery saver halves frame caps; thermal throttling demotes through the tier controller.
- **Zero cost when idle** is a performance gate: counters for submits, passes recorded and presents are zero in a static page
  and a test fails otherwise.

## 9. Input

- **Picking** is a CPU ray cast against world AABBs (a BVH over objects, refit by the transform domain; flat scenes under 64
  objects use a linear scan), then optionally triangles of geometry with a retained position copy (`pick="triangles"`; default is
  bounds, as ADR-099). The result is the nearest hit in tier-independent order (distance, then handle). Picking runs on
  pointer-up and click always, on move only when a handler for hover exists, at most once per frame. No GPU readback and no ID
  buffer in V1.
- **Events.** The 2D input dispatch delivers pointer events to the Stage node; the Stage maps the position into target space,
  picks, and calls the matching handler with the hit payload. `onPointerEnter` and `onPointerLeave` compare consecutive picks.
  Capture and bubble follow the 2D rules: a 3D event bubbles through the 3D parents and then continues as a 2D event on the Stage
  node unless a handler stops it.
- **Controls are components.** `<OrbitControls>` (V1) is a child element carrying limits, damping, pan and zoom switches and
  an optional `autoRotate`; it reuses the orbit camera math of ADR-099. Controls write the camera through the same slots as props
  (camera and target domain), so a controlled camera and a prop-driven camera are one mechanism. Later controls (map, a
  transform gizmo) are further components, never part of the Stage core.
- **Gesture arbitration with 2D scrolling.** The default is to **never trap the page**: a wheel over the Stage scrolls the
  page unless the Stage has focus (then it zooms) or the modifier for zoom is held; pinch zooms; on touch, a one-finger vertical
  drag scrolls and a one-finger horizontal drag or a two-finger gesture controls the camera, following the W3C touch-action
  model where the engine implements it (otherwise the gesture recognizers of [input.md](input.md) arbitrate; confirm in slice 4).
  An author can opt into `gesture="capture"` for a full-bleed Stage. Keyboard focus enters the Stage only when controls exist.

## 10. Accessibility

Normative rules live in [accessibility-v1](../specs/accessibility-v1.md); the Stage-specific ones:

- **Text alternative is required.** `alt` is a compile error when missing and a sandbox diagnostic for a generated scene. It is the
  name of the node at every tier and the `alt` of the Tier 0 poster. `description` is an optional longer text.
- **Scene description.** The Stage exposes role `img` with `aria-roledescription="3D scene"`, the alt as its name, and an
  automatic summary (object counts by kind and the labelled parts) as the description when the author gives none. Objects with a
  `label` are exposed as a bounded list (at most 64) of items, in a stable order (document order), selectable by keyboard.
- **Keyboard.** When controls exist the Stage is focusable: arrows orbit (5 degrees, Shift 15), plus and minus zoom, Shift with
  arrows pans, Home resets; Tab leaves. Every pointer operation including picking has a keyboard equivalent through the part list.
  A live region announces reset and load results.
- **Reduced motion.** The clock freezes at zero, damping and auto-rotate are off, camera moves jump, and animated tracks use the
  animation runtime's clamping. The static scene is complete and meaningful.
- **Forced colors and high contrast** do not recolor the 3D image; the focus ring is the node outline. A contrast note: text
  overlays use the 2D tree, which does respect forced colors.

## 11. Determinism and goldens

- Pixel goldens come from lavapipe only, in `tests/gpu/` with images in `tests/golden/gpu/`; the tier is forced by an injected
  value so a golden is independent of the machine. No golden depends on a downloaded model: scenes are built in code or from tiny
  embedded glTF fixtures (the ADR-099 rule).
- The scene advances on the fixed step with the manual clock; the seeded `rand(i)` is a counter hash with the scene seed; no wall
  clock, system font or random id enters a scene.
- Float rules: one rounding path (no fused-multiply-add variance across the ISA tiers: the portable reference is the contract,
  as in ADR-119), tolerances for shading goldens of one 8-bit step per channel like ADR-099, exact comparison for geometry-only
  goldens and for CPU outputs (scene dump, picking, Tier 0 projection).
- A scene dump format (canonical text) is the oracle for compiler, evaluator and builder tests.

## 12. Generative UI and security

### 12.1 Sandbox budgets

A model writes TSX in the Stage subset ([ADR-122](../../decisions/ADR-122-generative-ui-sandbox.md)). The grant carries a
**Stage budget**; each entry is checked statically where it can be and at run time always.

| Budget | Default for a generated Stage (**target**) | Enforced |
|---|---|---|
| objects (nodes) | 512 | at mount and on every create; a create over the budget is refused and counted |
| triangles per frame | 100,000 (Tier 1 limit) | static estimate from geometry and instance counts at validation, run time after culling |
| draw calls per frame | 64 | run time, extra draws dropped from the end of the sort order with a diagnostic |
| textures, texture bytes | 8, 32 MiB | at load, over-budget assets refused |
| lights | 4 | at validation |
| frame expression steps | 4,096 per step | run time (section 4) |
| tier cap | 2 | at selection |
| source size | the sandbox limit of ADR-122 | at parse |

- **Validation against the catalog.** The source is checked against `stage_elements.json` of the pinned catalog version: unknown
  element, prop type, range, children rule and tier gate errors are diagnostics before any object exists; on failure the previous
  scene stays and the host is told. This replaces a separate JSON schema (the ADR-122 alternative): the catalog **is** the schema,
  and its version is part of the compile-cache hash.
- **Allowed elements.** The default profile allows the V1 catalog except `<Model>`, `<BufferGeometry>` and `<Environment src>` unless
  the host grants asset ids. **No custom shaders, no raw buffers, no URLs, no network.** An asset id is a host-registered name; the
  sandbox cannot construct a path.
- **Interaction.** Pointer handlers call `onAction(name, payload)` like any generated handler; hit payloads are plain values.
- **Dormancy** follows ADR-122 decision 8: a dormant sandbox's Stage releases targets; its state cache keeps the scene's
  bound values, so a woken Stage rebuilds from IR and state without parsing.
- The spike numbers of [genui-spike.md](genui-spike.md) apply to the TSX pipeline; the Stage adds scene build time per object
  (**target** under 2 microseconds per created object) measured in slice 7.

### 12.2 Security of untrusted assets and input

- All asset bytes are untrusted. Limits are the ADR-099 table (file size, node, mesh, triangle, texture and image-byte counts,
  depth) checked **before allocation**; image dimensions are read from the header and the decoded size is bounded before decoding
  (decompression bombs); accessor ranges, index values, node cycles and integer overflows are validated for every access.
- Numbers entering the scene are sanitized: non-finite values are rejected, positions and scales are clamped to a configured
  range (default 1e6), a zero or negative scale is allowed but flagged degenerate, quaternions are normalized.
- Fuzz targets (libFuzzer where available, a deterministic corpus runner everywhere): the glTF parse and validate path (shared
  with Viewer3D), the Stage TSX front end entry, the `StageScene` command stream (random create, set, reparent, remove with stale
  handles), and the expression program decoder. A crash or a limit escape is a release blocker.
- A GPU watchdog is the frame-time controller (section 6.5) plus bounded draw and triangle budgets; there is no user shader, so
  there is no user-driven infinite loop on the GPU. A device-lost event recovers or falls to Tier 0.
- Stage never opens network connections; assets come through the bundle or a host-granted resource service.

## 13. Extensibility plan and RHI needs

The scene model (handles, SoA, domains, catalog, tiers) is built so each later feature is an addition at the edges. RHI
changes are known now and listed so none is a surprise ([ADR-049](../../decisions/ADR-049-backend-extensibility.md): minor,
additive, default off).

| Feature | How it lands | RHI change |
|---|---|---|
| Tiers 0 to 2, glTF static models, instancing, lights up to 8, MSAA | ADR-099 RHI 1.27 (depth target, depth and cull state, indexed draw, 3D capability) plus instance count and first instance on indexed draws | 1.27 (folded in) |
| Shadows | depth-only pass, shadow maps sampled in the material shader | **sampled depth** (capability field), 1.28 |
| Post-processing, HDR | half-float color target, post chain passes | **half-float color target**, 1.28 |
| IBL | prefiltered environment cube map and BRDF table | **cube maps** (and cube render for later reflection probes), 1.29 |
| Clustered lights | compute pass builds the light grid in a storage buffer | none (compute exists since 1.16); needs the `supports_compute` capability |
| Skinning, morph targets | joint palette and morph deltas in storage buffers, vertex shader reads by vertex index | none |
| Animation clips | sampled at the fixed step on the CPU into local transform arrays (a transform-domain write); channels from glTF; crossfade by weights | none |
| LOD, small-object culling | per-draw tests in the cull pass; LOD steps are geometry ids on the draw ref | none |
| Occlusion culling | compute Hi-Z pyramid from the previous depth; or CPU occluders for static scenes | uses sampled depth (1.28) |
| Material system growth | more material kinds and a **shader graph** compiled offline to GLSL permutations at build time; the material table row has reserved words so a new kind is a new row layout version | none (new SPIR-V in the registry) |
| Particles, GPU skinning, GPU culling | compute passes over storage buffers | none; multi-draw indirect would be one additive capability if measured necessary |
| Decals, billboards, 3D text | catalog elements; text from an SDF atlas of the existing text stack | none |
| KTX2 textures, texture streaming | loader and cache keys; residency by projected size | none (compressed texture formats are a separate additive capability if the device supports them) |
| Physics | out of scope: developer C++ or a package writing transforms through `StageHandle` | none |
| Metal, D3D12 | same RHI mapping table as ADR-099 | each backend maps the same fields |

Rules that keep this true: the material table and draw ref are versioned records with reserved space; shaders are chosen by a
permutation id, never by a string at run time; no pass assumes a fixed number of attachments beyond the per-tier list; the
frame graph's pass list is data per tier, so a new pass is a new row and its resource declarations.

## 14. Backend parity, testing and performance engineering

### 14.1 WebGPU, Wasm and Vulkan

Native uses Vulkan (D3D12 and Metal later); the Wasm preview uses WebGPU, **never Vulkan in Wasm**. Both implement the same RHI
fields (ADR-099 mapping table), the same permutations (GLSL to SPIR-V, WGSL from the registry via naga with the existing CI
validation), and the same catalog and scene runtime. Parity contract: scene dumps, picking and Tier 0 output are **bit-identical**
across backends; pixels are not required to match across backends and are checked with tolerance in the preview harness, while
the lavapipe goldens are the pixel authority. The Wasm cap is Tier 2 (section 6.2) until the size budget in
`tools/web_budgets.json` is re-measured with the Stage shaders and the loader.

### 14.2 Testing strategy

| Layer | Tests (deterministic, no wall clock, no GPU unless stated) |
|---|---|
| Scene core | handle generation and stale rejection, free list reuse, SoA transform sweep against a brute-force matrix product, dirty propagation and subtree scoping, property tests on random create, set, reparent, remove sequences |
| Culling and picking | frustum visibility equals brute force on random scenes for every ISA tier (ADR-119 portable reference), BVH ray cast equals linear scan, tie order |
| Compiler | catalog validation diagnostics (missing alt, unknown element, bad range, tier gate, frame expression grammar and 64-op limit), IR golden for `Stage` and `Stage3D`, **differential**: generated C++ scene dump equals evaluator scene dump |
| Tier selection | table-driven `choose_tier` over fake caps, clamp, minTier fallback, demotion with hysteresis on the manual clock |
| Renderer, null backend | recorded command stream: pass list per tier, sort order, indexed draws, state changes count, no recording when clean |
| Renderer, lavapipe | per-tier goldens (cube handedness, depth order, MSAA edge, light ramp, transparency order, instancing, Model fixture, shadows, IBL, post), a Stage inside a rounded 2D clip with an overlapping sibling |
| Equivalence | Tier 1, 2 and 3 renders of tier-neutral scenes within a perceptual tolerance of Tier 3, and exact equality of scene dump, picking, bounds and accessibility tree across tiers |
| Resources | budget refusal and the simplification order, cache sharing and the ledger, async load cancel on dormancy, device-loss recovery, eviction LRU, upload slice budgets |
| Power | zero submits and zero presents for a static Stage, window cap on animated Stages, dormancy release and one-frame-before-show |
| Input and a11y | pick payloads, enter and leave, wheel and touch arbitration, keyboard parity, snapshot of the accessibility tree, reduced motion static scene |
| Generative UI | sandbox grant limits, catalog schema, no-URL rule, budget refusal with the previous scene kept |
| Security | fuzz corpus runs for loader, front end, command stream and expression decoder; hostile-file table of ADR-099 |

### 14.3 Performance engineering

- **No allocation per frame.** Sort keys, draw lists, light lists, the per-frame arena and push-constant staging are preallocated
  at mount and grown only at structural changes; the allocation-budget gate asserts zero steady-state allocations per Stage.
- **Cache-line layouts.** The per-object arrays of section 2.1 are grouped so each pass touches few lines per object (culling reads
  24 bytes of bounds and 4 of flags; the transform sweep reads 16 hierarchy, 48 local and writes 48 world). A compile-time
  size check and a probe test, like the node groups, guard the record sizes.
- **Counters** in the diagnostics registry ([diagnostics.md](diagnostics.md)), per Stage and global: objects, draws, triangles
  submitted and culled, state changes, upload bytes per frame, bytes by ledger category, cache hit rates, expression steps,
  recorded versus clean frames, CPU time per pass, GPU time per pass where timestamp queries exist (an optional capability), the
  chosen tier, demotions and simplification steps.
- **Benchmarks and the ratchet.** The `stage_bench` scenes are: 10,000 static objects (idle and one transform write), 1,000 animated
  objects with expressions, a 200-draw PBR scene, a 100,000-instance field, glTF load and upload. Initial **targets** (to be
  measured at slice 3 and then enforced): transform sweep of 10,000 dirty objects under 0.3 ms, frustum cull of 10,000 objects under
  0.1 ms, idle frame cost zero, steady-state allocations zero, command recording of 256 draws under 0.4 ms CPU. Each slice
  records its numbers in the performance reports and the ratchet, which only tightens.

## 15. Delivery plan

Each slice is behavior plus tests plus docs and lands green on its own. Slices 3 onward depend on ADR-099's RHI slices (2 and
3) and loader slice (1). The first release is slices 0 to 7 (Tiers 0 to 2).

| Slice | Content | Tests expected |
|---|---|---|
| 0 | Scene core: handles, SoA storage, hierarchy, transform sweep, bounds, dirty domains, frustum culling, BVH picking, scene dump. CPU only, no RHI | scene core, culling and picking tests, a first `stage_bench` |
| 1 | Catalog (`stage_elements.json`), IR kinds `Stage` and `Stage3D` (spec update), front end diagnostics (alt, ranges, grammar), lowering, builder over the command API, evaluator support, `useStageClock` and frame expressions, ADR-090 note | compiler IR goldens, diagnostics tests, differential test, expression tests |
| 2 | Tier selection and budgets, Tier 0 poster and CPU projection, text alternative and a11y tree, reduced motion | tier table tests, Tier 0 goldens (CPU, exact), a11y snapshots |
| 3 | Renderer on RHI 1.27: opaque pass, Basic, Lambert and Standard materials, hemisphere and directional lights, MSAA, shaders and permutations, pipeline cache, per-tier targets | null-backend streams, lavapipe goldens, budget and idle tests, first measured numbers |
| 4 | StageHost and composition into the 2D scene, dirty-driven idle, dormancy release, window cap, picking and events, OrbitControls, gesture arbitration, keyboard parity | composition golden, power tests with the manual clock, input tests |
| 5 | Resources: caches and the ledger, budgets and the simplification order, async glTF `Model` via the shared loader, upload slices, eviction, device-loss recovery | cache and budget tests, loader fuzz corpus, recovery test |
| 6 | Transparency ordering, lights up to 8, `Instances`, animated values and tracks, `TierGate`, runtime tier demotion | transparency and instancing goldens, demotion tests |
| 7 | Generative UI: catalog allow list, Stage budget in the grant, run-time enforcement, asset id registry, sandbox tests; library component docs and spec `docs/specs/components/stage.md`; gallery page with a Tier 0 default | sandbox tests, budget refusal, gallery golden |
| 8 | Tier 3: RHI 1.28 (sampled depth, half-float target), shadows, post chain, FXAA | shadow, post goldens, equivalence tests |
| 9 | IBL: RHI 1.29 cube maps, environment, prefiltering at build or load, clustered lights | IBL goldens, clustering equivalence against the forward loop |
| 10 | WebGPU parity and Wasm budget re-measure; Metal and D3D12 mappings follow their backend plans | WGSL validation, parity harness |
| later | animation clips and skinning, LOD, occlusion, shader graph, texture streaming, KTX2 | one design addendum each |

## 16. Comparison with other libraries (design reference only)

**three.js** is an imperative scene-graph library: objects are created and mutated from JavaScript, a render function is called
each frame, and materials, geometry and textures are objects the app owns and disposes. Stage keeps its vocabulary (scene,
mesh, group, light, camera, controls) so the concepts transfer, but the app never mutates objects or owns a render loop; the
engine owns time, lifetime and budgets. **react-three-fiber** wraps three.js in a declarative reconciler where elements and props
map onto objects and a frame hook runs a callback; Stage takes that declarative form and replaces the callback with a pure
clock signal and bounded expressions, because the target has no JS runtime or free closures and because bounded cost is
required for generative UI. **Babylon.js** is a fuller engine (inspector, node material editor, physics, a large feature set,
engine-level scalability options and fallbacks); Stage borrows the idea of explicit scalability levels and an engine-managed
resource budget, but ships a small catalog and treats larger features (shader graph, physics) as later or out of scope. Nothing
is copied from any of them: no code, no identifiers beyond common graphics vocabulary, no assets or shader text.

## 17. Risks

- **Scope.** A scene engine is large; the slice plan makes Tier 0 and the scene core useful alone, and Tier 3 a second delivery.
- **Tier equivalence is a promise that needs tests.** Section 14.2 makes it a perceptual-tolerance test; if a feature cannot be
  made monotone it becomes an explicit `TierGate`.
- **RHI coordination with ADR-099.** Slice order depends on its RHI slices; question 9 of the ADR decides where instance
  counts and the later capabilities land.
- **Expression grammar creep.** Authors will ask for more per-frame logic; the answer is the developer class, and the grammar
  grows only by ADR amendment.
- **WebGPU depth and size** remain the least certain mapping (as ADR-099), hence slice 10 last.
- **Many Stages on a page.** Budgets, the window cap and dormancy bound it; the measured limit is a slice 4 deliverable.

# Stage: scene and elements

Part of the [Stage system design](README.md) (sections 1 to 3).

## 1. Goals, non-goals and the relation to Viewer3D

Goals: a general scene component with a three.js-like vocabulary and a declarative TSX surface; the same source on every
device through tiers; static scenes cost nothing; every cost bounded by data so a generative UI can host it; features and
performance that can grow without rewriting the scene model.

Non-goals: a game engine (physics, scripting, audio, networking), a runtime shader language, VR, a scene editor, a second GPU
abstraction. Physics and game logic are the developer class in C++ ([ADR-040](../../../decisions/ADR-040-generated-base-and-developer-class.md)).

**Viewer3D stays separate** ([ADR-099](../../../decisions/ADR-099-gltf-3d-viewer-and-rhi-3d-extension.md), [viewer3d.md](../viewer3d.md)):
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
[node-cache-line-groups.md](../node-cache-line-groups.md)): a pass reads only the arrays it needs.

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

The Stage element is **one** 2D node of role "native surface" ([native-render-surfaces.md](../native-render-surfaces.md)): a box
sized by layout like any element (CSS width, height, aspect ratio, flex item). Its 3D children are not nodes of that graph,
so a scene of 10,000 objects adds one node to layout, style and hit-test. The Stage owns an off-screen target sized to the box
in physical pixels times the display scale, capped by `maxPixelSize` (default 2048 on the long side, as ADR-099), and the 2D paint
slot draws one quad sampling it, like an offscreen layer ([gpu/offscreen-layers.md](../gpu/offscreen-layers.md)). Clipping,
rounded corners, opacity and ordering with later 2D siblings are therefore the layer rules, unchanged. When the target is
re-rendered the node is marked paint and render dirty, so damage is the box and the redraw plan scissors it
([ADR-083](../../../decisions/ADR-083-persistent-frame-target.md)); when other 2D regions are damaged, the retained target is
re-sampled and the 3D pass does not run.

## 3. Element model and compilation

### 3.1 Elements and the catalog

3D elements form a closed catalog in `ui/stage_elements.json`: element id, typed props with defaults and ranges, allowed
children, the tier at which each prop becomes effective, and the cost class used by budgets (for example "triangles from
geometry"). The catalog has an integer version; adding an element or prop is additive; the front end and the sandbox validate
against it. Implemented as a constexpr table (`src/stage/catalog_table.cpp`) with a canonical JSON export checked in as
`src/stage/stage_elements.json` (see [15.1](delivery.md#151-status-of-the-implementation)). Prop value types: number, vec2, vec3, vec4, quaternion, color (parsed with the existing color parser, stored as
linear float RGBA), enum, asset id, handler, expression. Element names are static identifiers (ADR-120), so the compiler knows the
whole element set of a Stage at build time, apart from conditionals and keyed lists.

### 3.2 IR: two additive kinds

The IR spec ([ir-v1.md](../../specs/ir-v1.md)) lists closed node kinds, with `CustomElement` a leaf. Stage adds, at the next IR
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
([compiler-node-state.md](../compiler-node-state.md)). The evaluator (genui, Studio preview, Wasm preview) walks the IR and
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
[ADR-124](../../../decisions/ADR-124-promise-style-handler-apis.md): a handler is owned by its component, runs at a frame boundary
and is cancelled with the Stage when it unmounts or goes dormant. A handler never receives a pointer into scene storage, only a
payload value (name, point, normal, distance, uv).

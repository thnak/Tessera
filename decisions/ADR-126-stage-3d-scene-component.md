# ADR-126: Stage, a tiered 3D scene component with a declarative three.js-style TSX API

- Status: Accepted
- Date: 2026-12-10
- Area: rendering
- Issues: #1580
- Evidence: Accepted (owner, 2026-12-30, #1580); Tier 0, the CPU-only scene core and catalog/element builder are in [src/stage](../src/stage/stage_elements.json) and [stage design](../docs/design/stage/README.md); the GPU tiers and host integration are not built (#1907).
- Related: [ADR-099](ADR-099-gltf-3d-viewer-and-rhi-3d-extension.md) (Viewer3D and the additive RHI 3D extension, reused), [ADR-119](ADR-119-platform-and-hardware-capabilities.md) (capability dispatch), [ADR-087](ADR-087-dormant-subtrees-and-windowing.md) (dormancy and parking), [ADR-083](ADR-083-persistent-frame-target.md) (frame target and offscreen composition), [ADR-090](ADR-090-no-imperative-animation-apis.md) (no imperative timing API, amended here for Stage only), [ADR-122](ADR-122-generative-ui-sandbox.md) (generative UI sandbox), [ADR-124](ADR-124-promise-style-handler-apis.md) (handler lifetimes), [ADR-040](ADR-040-generated-base-and-developer-class.md) (generated base and developer class), [ADR-049](ADR-049-backend-extensibility.md) (RHI versioning), [ADR-028](ADR-028-custom-native-elements.md), [ADR-019](ADR-019-power-aware-runtime.md), [ADR-009](ADR-009-deterministic-headless-golden-tests.md), [ADR-120](ADR-120-build-time-names-and-style-tables.md), [system design](../docs/design/stage/README.md), [viewer3d design](../docs/design/viewer3d.md), [custom-elements-v1](../docs/specs/custom-elements-v1.md) section 7, [ir-v1](../docs/specs/ir-v1.md), [jsx-subset-v1](../docs/specs/jsx-subset-v1.md), [dependencies](../docs/specs/dependencies.md)
- Terms: a **Stage** is one 3D scene shown inside an ordinary 2D box; a **tier** is a fidelity level of the Stage renderer (not the ISA tier of ADR-119, which is a kernel variant); **PBR** is physically based rendering; **IBL** is image-based lighting (an environment image as the light source); **MSAA** is multisample anti-aliasing; a **handle** is a generation-checked index naming a scene object; the **RHI** is the render hardware interface; a **golden** is a deterministic reference image.
- History: **Accepted** (owner, 2026-12-30); the GPU tiers are tracked on [#1907](https://github.com/thnak/Tessera/issues/1907). Previously **Proposed**, with the owner decisions of 2026-12-10 recorded below (issue #1580: the name Stage, a general component, Tier 0 plus capability tiers, Viewer3D stays separate; the 12 design questions are decided in "Owner decisions")

## Context

Apps want 3D that is more than one model on a turntable: a product configurator with several parts and lights, a data
scene, an illustration the model of a chat answer writes, a small game board. ADR-099 answers one slice (view a glTF
file with an orbit camera) and the owner keeps that component as it is. What is missing is a **scene**: objects with a
hierarchy, materials, lights, cameras, picking and animation, described in TSX, running on every device from a phone
to a workstation, and cheap enough to sit in a scrolling page and in a generative UI.

Three facts shape the design:

- **Tessera compiles TSX to C++.** There is no JS runtime in production and no free closure
  ([ADR-024](ADR-024-native-first-boundaries.md), [jsx-subset-v1](../docs/specs/jsx-subset-v1.md)). three.js is imperative
  (`new Mesh(...); scene.add(mesh); mesh.rotation.y += dt` inside a render callback). That style cannot be lowered. The
  react-three-fiber style, a declarative tree of elements whose props are values, can.
- **The device range is wide.** A software Vulkan driver, a virtual GPU, an integrated GPU on a low-memory phone and a
  discrete GPU must all show the same scene, differing in fidelity and never in meaning (ADR-119 decision 2: every tier
  of a dispatcher produces the same result class).
- **Generative UI is a client** ([ADR-122](ADR-122-generative-ui-sandbox.md)): a model writes the scene, so every cost
  must be bounded by data (triangles, draw calls, texture bytes, expression steps), and every asset must be named by an
  allow list.

Existing parts reused unchanged: offscreen layers and sampled render targets ([gpu/offscreen-layers.md](../docs/design/gpu/offscreen-layers.md)),
the frame loop and render-on-demand pacing, dormancy ([ADR-087](ADR-087-dormant-subtrees-and-windowing.md)), the async
runtime, the capability registry, the diagnostics counters, the animation runtime's reduced-motion clamping, and the
planned ADR-099 pieces (the RHI 1.27 depth and indexed-draw extension, the cgltf loader and its validation layer, the
orbit camera math).

## Decision

### 1. Stage is a general component with a declarative element tree

`<Stage>` is a library element that is a **box in the 2D layout**. It owns a retained 3D scene (not part of the 2D
scene graph) and an off-screen target that the 2D scene composites like any layer: clipped, ordered, rounded, overlapped
by later 2D nodes. Its children are 3D elements (`Group`, `Mesh`, lights, cameras, controls, `Model`, `Environment`,
`Post`) that are **not** layout nodes. Sizing, background, border, overflow and focus use the normal CSS box.

**The API is three.js-like in vocabulary and react-three-fiber-like in form, and it is declarative.** Said plainly,
because it decides what authors can write:

- There is **no imperative object API in TSX**: no `new`, no `scene.add`, no `mesh.position.set`, no mutation of an
  object from a callback, no raw render loop. A scene is the value of the element tree for the current state.
- State changes through ordinary component state (`useState`, props, observables, ADR-122 service data). An element's
  props are bound to slots; a change writes **one field of one handle** and marks the matching dirty domain. There is no
  tree diff over untouched elements.
- Per-frame behavior is not a callback. `useFrame` is **not** provided (ADR-090). Time reaches the scene as a typed
  **clock signal** (`useStageClock()`) read inside prop **frame expressions**: pure, bounded arithmetic over the clock,
  props and state, lowered to a small expression program the Stage evaluates each fixed step ([design note, section 4](../docs/design/stage/expressions-and-pipeline.md)).
  Stateful per-frame logic (physics, game rules, procedural meshes) is C++ in the developer class (ADR-040) through a
  typed `StageHandle`, never TSX.
- Imperative needs have a typed escape: the developer class gets a `StageHandle` (raycast, camera set, snapshot, find by
  name, set budget) that uses the same handles and the same dirty domains as the declarative path.

Example (the shape, not the final prop set):

```tsx
function Turntable() {
  const clock = useStageClock();            // a signal, not a callback
  const [picked, setPicked] = useState("");
  return (
    <Stage alt="A red box turning on a table" minTier={0} maxTier={3} poster="img/box-poster.png"
           camera={{ position: [3, 2, 4], target: [0, 0.5, 0], fov: 45 }}>
      <OrbitControls damping />
      <HemisphereLight sky="#ffffff" ground="#445566" intensity={0.6} />
      <DirectionalLight position={[5, 8, 3]} intensity={2} castShadow />
      <TierGate min={2}><Environment preset="studio" /></TierGate>
      <Group position={[0, 0.5, 0]} rotation={[0, clock.elapsed * 0.4, 0]}>
        <Mesh name="box" label="Box" onClick={() => setPicked("box")}>
          <BoxGeometry size={[1, 1, 1]} />
          <StandardMaterial color="#cc3333" metalness={0.1} roughness={0.5} />
        </Mesh>
      </Group>
    </Stage>
  );
}
```

### 2. Compilation: additive IR kinds, one runtime for compiled and evaluated code

Two new IR node kinds, additive under the IR spec's minor-version rule: **`Stage`** (a leaf of the 2D tree: it holds the
Stage props and owns the 3D subtree) and **`Stage3D`** (a 3D element: an `element` id from a static catalog
`ui/stage_elements.json`, typed props, children only of kind `Stage3D` or the existing `Conditional`, `For` and
`Slot` control nodes). The catalog is data, versioned, and part of the compile-cache hash of ADR-122. Both the generated
C++ and the evaluator (genui, Studio preview) build the scene through **one** `StageScene` command API
(create, set-field, reparent, remove, all by handle), so there is one runtime and the differential property of the IR
spec holds: the same source gives the same scene dump. Element names are static (ADR-120); dynamic element types are a
compile error.

### 3. Mapping from three.js concepts

Status: **V1** (this ADR's delivery plan reaches it by slice 7), **later** (planned, needs its own slice or ADR),
**rejected** (will not be provided, with the reason). Each three.js name is design reference only; Stage takes no code
and no identifier from it beyond common graphics vocabulary.

| three.js concept | Stage form | Status |
|---|---|---|
| Scene | `<Stage>` root: scene background (`background`), fog (`<Fog>`), environment | V1 |
| Object3D (transform, visibility, name, parent) | common props on every 3D element: `position`, `rotation` (Euler XYZ, radians) or `quaternion`, `scale`, `visible`, `name`, `label` (a11y), `layer` (picking and camera masks); hierarchy is element nesting | V1 |
| Group | `<Group>` | V1 |
| Mesh | `<Mesh>` with a geometry child and a material child (or `geometry` and `material` props naming typed values) | V1 |
| BufferGeometry, primitive geometries | `<BoxGeometry>`, `<SphereGeometry>`, `<PlaneGeometry>`, `<CylinderGeometry>`, `<ConeGeometry>`, `<TorusGeometry>`, `<CapsuleGeometry>` | V1 |
| BufferGeometry from arrays | `<DynamicGeometry source>` (a versioned geometry resource written by developer code or an engine pass) and `<BufferGeometry positions normals uvs indices>` for small static data, hard-capped (generative UI: off by default) | later (data layer, decision 12) |
| InstancedMesh | `<Instances count transforms colors>` over one geometry and material, transforms from a bound array | V1 (slice 6) |
| Material: Basic, Lambert, Standard (PBR metal-rough) | `<BasicMaterial>` (unlit), `<LambertMaterial>`, `<StandardMaterial>` (color, metalness, roughness, emissive, opacity, side, maps) | V1 |
| MeshPhysical, Toon, Matcap | `<PhysicalMaterial>` (clearcoat, transmission), others | later |
| ShaderMaterial, RawShaderMaterial, onBeforeCompile | none: a shader graph with offline-compiled permutations is the planned extension; no runtime shader text | rejected for V1 (security, tier equivalence, no runtime shader compile), shader graph later |
| Texture, TextureLoader | a string `src` on a material map prop (asset bundle id), optional `<Texture>` element for color space, wrap, repeat; KTX2 later | V1 (src), later (options) |
| Light: Ambient, Hemisphere, Directional, Point, Spot | `<AmbientLight>`, `<HemisphereLight>`, `<DirectionalLight>`, `<PointLight>`, `<SpotLight>` (`castShadow` honored from Tier 3) | V1 (shadows: Tier 3, slice 8) |
| RectAreaLight, LightProbe | none | later (probe) / rejected (area light) |
| Camera: Perspective, Orthographic | `<PerspectiveCamera>`, `<OrthographicCamera>` (`makeDefault`); the `camera` prop of `<Stage>` is shorthand | V1 |
| Raycaster, pointer events | `onClick`, `onPointerDown`, `onPointerMove`, `onPointerEnter`, `onPointerLeave` on `Mesh` and `Group` with a typed hit payload (object name, world point, normal, distance, uv when available); `StageHandle::raycast` in C++ | V1 |
| Clock, requestAnimationFrame, useFrame | `useStageClock()` signal (elapsed, delta, frame) in frame expressions; **no callback** | V1 (as a signal), callback rejected (ADR-090, no closures) |
| Animated values (tween libraries) | `useAnimatedValue` and `@keyframes`-style tracks on props (animation runtime, reduced-motion clamped) | V1 |
| GLTFLoader | `<Model src="...">` (cgltf and the validation layer of ADR-099, shared; async load, placeholder until ready); named nodes addressable with `<Part name="...">` overrides | V1 (slice 5) |
| AnimationMixer, AnimationClip | `<Model animation="Walk" playing time loop>` sampled at the fixed step into local transforms | later |
| SkinnedMesh, morph targets | skeletal and morph playback of glTF | later |
| OrbitControls | `<OrbitControls>` child (limits, damping, pan, zoom, auto-rotate); MapControls later | V1 |
| TrackballControls, FlyControls, PointerLockControls, TransformControls, DragControls | none in V1 | rejected for V1 (gesture arbitration with page scrolling, a11y cost); TransformControls and DragControls later for editor use |
| EffectComposer, post-processing passes | `<Post>` with a fixed list: `<Tonemap>`, `<Bloom>`, `<Vignette>`, `<Fxaa>` (Tier 3) | V1 (slice 8) |
| Custom passes, ShaderPass | none | rejected for V1 (as ShaderMaterial) |
| Environment maps, PMREMGenerator | `<Environment preset or src>` (IBL, Tier 3; Tier 2 uses its diffuse average as an ambient term) | V1 (slice 9) |
| Shadows (shadow maps) | `castShadow` and `receiveShadow` props | V1 (Tier 3, slice 8) |
| LOD | `<Lod>` with distance steps over child geometry | later |
| Sprite, CSS2DRenderer labels | `<Billboard>` (a handful, with 2D children as an overlay anchored to a 3D point) and `<Label>` (glyph quads from an SDF atlas, many) | later (data layer, pulled forward, decision 12) |
| Points, Line, LineSegments | `<Points>`, `<Line>`, `<LineSegments>` (screen-space wide lines, point sprites), `<LineField>` and `<Points>` over columnar data | later (data layer, pulled forward, decision 12) |
| TextGeometry, Text3D | `<Text3D>` from the SDF atlas of the text stack | later (data layer, decision 12) |
| Helpers (GridHelper, AxesHelper) | `<Grid>`, `<Axes>` | later |
| Physics (cannon, rapier bindings) | none | rejected (out of scope: developer C++ or a package) |
| WebXR, VR | none | rejected for V1 |
| Scene serialization (JSON, ObjectLoader) | the TSX tree and its catalog version are the description | rejected (a second language, ADR-122 alternative) |

### 4. Tiers selected by capability, declared by the author

| Tier | Name | Intent |
|---|---|---|
| 0 | poster | No GPU 3D: a poster image, or a CPU projection (flat or wire drawn with the 2D renderer) with the text alternative; always available |
| 1 | low | Integrated GPU, mobile, low memory: capped triangles and textures, no MSAA, no shadows, 30 fps cap |
| 2 | standard | PBR-lite, MSAA, several lights, instancing, 60 fps |
| 3 | high | Shadows, IBL, post-processing, clustered lights, display-rate cap |

The numbers per tier (triangle, draw-call and texture budgets, lights, required RHI capabilities) are in the design note: [section 6](../docs/design/stage/tiers-and-resources.md), as design targets to be confirmed by the benchmarks.

1. **Selection is a pure function** of the ADR-119 registry snapshot (GPU class, memory class, the 3D capabilities of the
   device), the app's declared range and the memory-pressure level. It is deterministic and tested with
   `ScopedPlatformCaps`. Software and no-GPU classes select Tier 0; the device's 3D capability flags
   (ADR-099 section 4.2: the capability, never the backend name, is the authority) gate each tier.
2. **An author declares** `minTier` (default 0), `maxTier` (default 3) and optionally `preferredTier`. Below `minTier` the
   Stage shows Tier 0 and fires `onTierUnmet` once. Above `maxTier` it stays at `maxTier`.
3. **Equivalent result per tier.** The scene means the same on every tier: geometry, transforms, visibility, camera, colors,
   picking results and the text alternative are tier-independent. Only declared degradable features change (MSAA, shadows,
   IBL, post, texture resolution, light count by a deterministic importance order, frame cap). Tier-specific extra content is
   explicit (`<TierGate min max>`), never implicit.
4. **Runtime adaptation** demotes one tier at a time after sustained over-budget frame time (with hysteresis and a
   diagnostic), never below `minTier` (below it: Tier 0). Promotion needs an explicit re-evaluation (device or window
   moved), so a Stage never flaps.

### 5. Off-screen, power and dormancy follow the existing rules

A static Stage idles with zero presents. It records its 3D pass only when dirty, and the 2D composite uses the retained
target, so damage from other 2D nodes re-samples a texture and re-renders nothing. A Stage with a clock expression
renders at the tier's frame cap only while visible. A Stage in a parked or dormant subtree (ADR-087) records nothing,
pauses its clock and, after a grace period, releases its target and transient resources while keeping CPU scene state
and the last poster frame; it re-renders one frame before it is shown again. Hidden windows pause. A window-wide cap bounds
the number of continuously animating Stages.

### 6. Resources are shared, budgeted and loaded off the UI thread

One `StageRenderer` per device (shared pipelines, shared content-hashed geometry and texture caches, a target pool) with
one scene per Stage. Every Stage and the renderer have byte budgets charged to existing RHI memory categories
(`Model3D` from ADR-099, plus the render-target category), with a finer ledger (geometry, texture, target, shadow, post,
staging) in diagnostics. Assets load, parse, validate and decode on the async runtime and upload in byte-budgeted
slices on the UI thread (the ADR-099 rule). Over-budget loads fail with a typed error and the Stage keeps its previous
state and lower fidelity (texture downscale, then drop optional maps) before it fails.

### 7. RHI: build on ADR-099's extension, name the extra bumps up front

Tiers 0 to 2 need exactly the ADR-099 RHI 1.27 surface plus instance count and first instance on indexed draws (decided: added
to ADR-099's draw additions before 1.27 lands; the first RHI slice confirms it against the current `draw` signature). Tier 3 needs further additive steps, known now so none is a surprise and owned by the Stage slices 8 and 9: **sampled depth** (shadow
maps) and a **half-float color target** (HDR post) as 1.28, then **cube maps** (IBL) as 1.29. All are capability fields on
`Draw3dCapabilities` and default to off, as in ADR-099. Skinning, morph targets, instancing, LOD, culling and
particles use storage buffers, push constants and the existing compute path and need no RHI change (design note: [section 13](../docs/design/stage/extensibility.md)).
Never Vulkan in Wasm: the WebGPU backend maps the same additions (the ADR-099 table).

### 8. Generative UI is a first-class client

The Stage catalog is part of the sandbox allow list. A grant carries a **Stage budget** (nodes, triangles, draw calls,
texture bytes, lights, expression steps per frame, tier cap); assets are named by host-registered ids from an allow list
and never by URL; no custom shaders, no raw buffers, no network. The sandbox validates the source against the catalog
before anything is built (a violation is a diagnostic, the previous scene stays), and every budget is also enforced at run
time. The `alt` text is required and is what a screen reader reads.

### 9. Accessibility and determinism are part of the contract

`alt` is a compile error when missing (as Viewer3D). The scene exposes an automatic summary plus author `label`s on
interactive parts; the camera is keyboard controllable; reduced motion freezes the clock and disables damping and
auto-rotate. Goldens come from lavapipe only, at a fixed step, with seeded data and the tier forced by test injection;
there is no wall clock in the scene.

### 10. Viewer3D stays separate; Stage shares low-level modules with it

The two components have separate public APIs and lifecycles. Both use a common low-level library (camera math, glTF
parse and validation, the CPU model, the RHI 3D helpers). Stage does not extend Viewer3D, and Viewer3D does not depend on
the Stage scene.

### 11. Order and releases

The delivery slices are in the design note: [section 15](../docs/design/stage/delivery.md): scene core and catalog first (CPU only, no RHI), then Tier 0 and
selection, then the renderer on RHI 1.27, composition and input, resources and glTF, instancing and expressions, generative
UI, then Tier 3 features, then WebGPU parity. The Stage renderer slices wait on the ADR-099 RHI slices (2 and 3). The **first
release is Tiers 0 to 2** with glTF models and instancing (slices 0 to 7); Tier 3 (shadows, IBL, post) is a second delivery, so the
first release does not wait on RHI 1.28 and 1.29.

### 12. Data and simulation layer (after V1)

Stage V1 is one scene node per object. Visualization kinds the owner listed for later (geometric, graph, physics-based,
spatial and procedural) need four additions, all additive and none in V1: **(a)** a columnar data path (typed arrays of
positions, colors, sizes and ids bound to instances, points and lines, with dirty-range uploads and picking over the arrays);
**(b)** a versioned dynamic geometry resource produced by developer code, a worker or an engine compute pass; **(c)** lines,
points, billboards and labels, pulled forward from "later" (screen-space lines, point sprites, 3D text from the SDF atlas,
depth sorting for transparency); **(d)** a deterministic fixed-step simulation system interface whose snapshot reaches the scene
at a frame boundary, with a Tier 0 fallback of a precomputed layout or the poster. Constraints that stay: no runtime shader
language, frame expressions stay small (ADR-090), heavy computation comes from developer code, engine-provided algorithms
(extrusion, lathe and terrain elements are candidates, later) or engine compute passes. Specified in
[the design note, section 13.2](../docs/design/stage/extensibility.md#132-data-and-simulation-layer-after-v1); tracked in
[#1586](https://github.com/thnak/Tessera/issues/1586). A declarative timeline may be considered later and is not planned.

## Consequences

- One new component, two additive IR kinds, one scene runtime shared by compiled apps, the evaluator and Wasm preview.
- Authors lose imperative three.js idioms (render callbacks, mutation). In exchange they get lowerable code, cheap updates
  and a runtime that can skip work. Code ported from three.js needs a structural rewrite; the mapping table is the guide.
- ADR-090 gets a narrow carve-out (`useStageClock` and frame expressions, inside a Stage subtree only); `useFrame` stays
  rejected with a diagnostic that names `useStageClock`.
- A Stage costs one scene object and one target while live. Many live Stages are bounded by the window-wide cap and the
  budgets; the dormancy release keeps memory flat in a long scrolling page.
- Tier 0 makes 3D accessible everywhere, including headless runs and software GPUs, at the price of authoring a good
  alternative text (and optionally a poster).
- Two components that look similar (Viewer3D and Stage) need clear docs: Viewer3D is "show this model", Stage is "build
  this scene".
- Software Vulkan drivers (lavapipe) default to Tier 0 in production; tests and goldens force a tier. The Wasm preview is capped at Tier 2.
- The first release (Tiers 0 to 2) does not depend on RHI 1.28 or 1.29; Tier 3 follows as a second delivery.
- Data-scale visualizations (graphs, point clouds, simulations) are reachable later through additive catalog elements and resources, without changing the scene model or the RHI beyond optional capabilities.
- The renderer is a new large subsystem; the plan keeps each slice under the file-size rules and green on its own.

## Alternatives rejected

- **An imperative Object3D API in C++ and TSX (a three.js port).** Cannot be lowered from TSX (no closures, no JS), invites
  per-frame mutation and defeats idle rendering and static analysis of budgets.
- **Embedding three.js, Babylon.js or a native engine** (Filament, bgfx): a JS runtime in production or a second device
  owner beside the RHI, large dependencies, and no control of tiers, budgets or the sandbox. Used as design references only.
- **Extending Viewer3D into a scene component:** against the owner decision; the viewer's contract (one model, a fixed
  rig) stays small and stable.
- **A custom element leaf with an opaque scene blob** (custom-elements-v1 section 7): no fine-grained updates, no budgets
  by element, no evaluator parity; the leaf form stays for hand-written native 3D.
- **Scene nodes as `ui::Node` children:** pollutes the 2D node footprint and the cache-line groups (PR #1578) and
  tempts layout and style into 3D.
- **A single fidelity (no tiers) or tier by backend name:** fails the device range; the capability is the authority.
- **Deferred shading:** MSAA, transparency and bandwidth on tilers all work against it; forward and clustered forward are
  chosen (design note: [section 5](../docs/design/stage/expressions-and-pipeline.md)).
- **Runtime shader compilation or user shaders in V1:** breaks the no-runtime-shader rule, the tier equivalence contract
  and the sandbox.
- **JSON scene description as the model's input:** ADR-122's reasoning applies (a second language).

## Owner decisions (Decided 2026-12-10)

The owner approved the recommended answer to each of the 12 questions raised with this proposal.

1. **One shared renderer.** One renderer per device with shared pipelines and caches, one scene per Stage.
2. **Schema versioning.** An integer catalog version in `stage_elements.json`, additive within a major version, hashed into the
   compile cache and pinned by a generative UI profile; unknown elements are diagnostics.
3. **Shared runtime.** Stage and Viewer3D share only the low-level library (decision 10) now; a Viewer3D-as-Stage-preset is
   decided after Stage slice 5 with measurements.
4. **Tier naming.** Numbers in code (`Tier0` to `Tier3`) and TSX (`minTier={1}`), with the names poster, low, standard, high
   accepted as strings and used in docs and diagnostics.
5. **Gallery minimum tier.** Every gallery page declares `minTier={0}` with a poster so it works on every machine; showcase pages
   that need Tier 2 say so and show their poster below it.
6. **ADR-090 carve-out.** `useStageClock` and frame expressions are allowed inside a Stage subtree: a signal, not a callback, and it
   only drives props. `useFrame` stays rejected.
7. **Poster.** `alt` is always required and the poster is optional: Tier 0 projects the scene on the CPU when it is under 2,000
   triangles, and shows a labelled placeholder with the alt text above that unless a poster exists.
8. **Software Vulkan in production.** A lavapipe or other software GPU class defaults to Tier 0; tests and the gallery goldens
   force a tier.
9. **RHI timing.** Instance count and first instance are added to ADR-099's draw additions before 1.27 lands; sampled depth,
   half-float targets and cube maps are 1.28 and 1.29, owned by Stage slices 8 and 9.
10. **V1 scope.** Tiers 0 to 2 plus glTF models and instancing; shadows, IBL and post (Tier 3) are a second delivery.
11. **Generative UI and models.** Host allow-listed assets only in the first release, no model-supplied buffers.
12. **WebGPU tier cap.** The Wasm preview is capped at Tier 2 until the size budget is re-measured with the Stage shaders.

Also decided: no declarative timeline element or hook now (it may be considered later), and the data and simulation layer of
decision 12 is recorded as after V1.

## Follow-up

- Implemented so far (CPU only): the scene core (slice 0), the catalog and element builder (the part of slice 1 that does not
  need the IR), tier selection and the Tier 0 projection (slice 2). Status, what is deferred and why, and the findings on the
  three unverified RHI details are in [the design note, section 15.1](../docs/design/stage/delivery.md#151-status-of-the-implementation).

- Update the IR spec (`Stage`, `Stage3D`) and the JSX intrinsics spec in the slice that adds the catalog; write
  `docs/specs/components/stage.md` when the props freeze.
- Add instance count and first instance to ADR-099's draw additions and the Stage RHI steps (1.28, 1.29) to its plan (decision 9).
- Issue [#1586](https://github.com/thnak/Tessera/issues/1586): the data and simulation layer, after V1.
- Add the `useStageClock` line to ADR-090 and the `TESSERA_REACT_TIMING_API` message in the same slice as the lowering.
- Add a `THIRD_PARTY_NOTICES.md` and dependencies entry only if a slice adds a dependency; none is planned beyond ADR-099's cgltf.

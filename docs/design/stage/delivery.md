# Stage: testing, delivery plan, comparison and risks

Part of the [Stage system design](README.md) (sections 14 to 17).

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
- **Counters** in the diagnostics registry ([diagnostics.md](../diagnostics.md)), per Stage and global: objects, draws, triangles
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
| D0 | **After V1.** Columnar data path ([13.2](extensibility.md#132-data-and-simulation-layer-after-v1), gap a): `ColumnSet`, `<Points>`, `<InstancedField>`, dirty-range uploads, BVH picking over arrays, decimation by tier. Needs slices 3 and 5 | ColumnSet validation fuzz, copy-stream equality, pick equals brute force, 10,000 point golden |
| D1 | **After V1.** Lines, points and labels (gap c): screen-space lines, point sprites, SDF labels, billboards, sorting per tier | quad expansion exact tests, line and label goldens, atlas budget, sort-order tests |
| D2 | **After V1.** Dynamic geometry resource (gap b): `DynamicGeometry`, `GeometryWriter`, versioned swap, budget and invalidation; engine generators (extrusion, lathe, terrain) as a later row | atomic swap golden, budget refusal, writer fuzz, compute versus CPU reference |
| D3 | **After V1.** Simulation systems (gap d): `StageSystem` interface, snapshots at frame boundaries, worker and compute placement, a force-layout kernel, Tier 0 precomputed fallback | determinism hash, snapshot atomicity, catch-up cap, demotion, reduced-motion settled layout |
| later | animation clips and skinning, LOD, occlusion, shader graph, texture streaming, KTX2 | one design addendum each |

### 15.1 Status of the implementation

Library `tessera_stage` (`include/tessera/stage/`, `src/stage/`), CPU only, no RHI. Tests: `stage_scene`, `stage_catalog`,
`stage_tier`, `stage_tier0`, `stage_frame`, `lowering_stage`, `codegen_stage_golden`, `codegen_stage_runtime`.

| Slice | Done | Not done (and why) |
|---|---|---|
| 0 | handles (20 bit index, 12 bit generation, stale rejection, free list reuse), SoA storage in 64-byte-friendly groups (hierarchy 16 B, local 48 B, world 48 B, bounds 24 B), linear parent-first transform sweep that recomputes only dirty subtrees, six dirty domains and the scene summary, visibility inheritance, world boxes of meshes, frustum culling, ray picking (linear reference and a BVH over world boxes, ties to the lower slot), canonical scene dump, tests against brute force on seeded random scenes | BVH is rebuilt lazily, not refit (a refit is an optimization once `stage_bench` shows the rebuild matters); group bounds; `stage_bench` and its ratchet entry (the targets of 14.3 are unmeasured) |
| 1 | catalog as a constexpr table with canonical JSON export (`src/stage/stage_elements.json`, kept equal by a test; the ADR names `ui/stage_elements.json`, a top-level `ui/` directory does not exist and the file lives beside the table it mirrors), element builder over the `StageScene` command API with the front-end diagnostics (missing alt, unknown element or prop, bad range or value, bad child, rotation conflict, tier range, mesh without geometry, duplicate camera, node and triangle budgets), `TierGate` evaluated at build, an all-or-nothing build (a rejected tree builds nothing), a test that the builder output equals the command-API output | IR kinds `Stage` and `Stage3D`, the TSX front end and lowering, generated C++, the evaluator hookup, `useStageClock` and frame expressions and the compiled-versus-evaluated differential test: see 15.3. Left for the Stage host (slice 4): events, refs, conditional and list children of 3D elements, per-handle incremental writes from generated code |
| 2 | `choose_tier` (table 6.2) over a registry snapshot plus device capability flags, clamping and the minTier fallback, the governor (demotion with hysteresis, no automatic promotion), tier budgets, Tier 0 CPU projection with exact goldens, the text alternative (`describe_scene`) | the accessibility tree node and reduced-motion wiring (they live in the 2D scene, slice 4), the poster as a 2D image node, the labelled placeholder drawing (the projection reports `over_budget` and the host draws the placeholder), reading the device flags from the RHI (the RHI 1.27 fields do not exist yet, so `StageDeviceCaps` is a plain struct tests inject) |
| 3 onward | not started | they need the RHI 1.27 extension of ADR-099 |

Tier 0 as implemented: the scene is culled against the camera frustum, the triangle count of the visible meshes is checked against
the 2,000 budget (over it the status is `over_budget`), meshes are tessellated with a fixed tessellation (box 12, plane 2,
sphere 12 segments by 6 rings = 120 triangles, tables written out so no libm call is involved), triangles are projected, rounded to
1/16 pixel, back faces are dropped (planes are double sided), triangles with a vertex behind the near half-plane are skipped
instead of clipped, the rest are sorted far to near by mean clip depth (stable) and filled with integer edge functions with a
direction-based tie rule on shared edges, so the output does not depend on the compiler. Shading is flat per face (the scene's lights shade the faces, a cheap deviation from the table 6.1 entry "none"): a headlight
when the scene has no lights, otherwise ambient, hemisphere, directional and point terms; `BasicMaterial` is unlit. Colors are
stored in a working space that is the sRGB value squared and encoded back with a square root (gamma 2.0, because `sqrt` is exact
and a `pow`-based curve is not); `srgb_to_working` is the single place to switch to the exact curve when the GPU tiers land.
Goldens are the FNV-1a fingerprint of the RGBA bytes plus probe pixels, not PNG files; they depend on `sin`, `cos` and `tan`
results only through the scene's camera and Euler fields, and the pinned scenes avoid Euler angles.

### 15.3 TSX front end, IR and generated code (slice 1 remainder)

- **TSX.** `<Stage alt=...>` takes the box props of a `View` plus the catalog props of the Stage root; its children are catalog
  elements written by id (`<Group>`, `<Mesh>`, `<BoxGeometry>`, ...), with vectors as array literals (`position={[0, 1, 0]}`). The
  one table is `stage_elements.json`; the front end links the catalog and reports `TESSERA_STAGE_ALT`, `_UNKNOWN_ELEMENT`,
  `_UNKNOWN_PROP`, `_BAD_CHILD`, `_NESTED`, `_BAD_RANGE`, `_PROP_TYPE`, `_MISSING_PROP`, `_ROTATION_CONFLICT`, `_FRAME_EXPR`,
  and the deferred forms `_DYNAMIC_CHILD` (conditional or list children) and `_UNSUPPORTED` (events, `key`, `ref` on a 3D element).
- **Clock.** `const clock = useStageClock();` is a core hook (no argument, no re-render): `clock.elapsed`, `clock.delta` and
  `clock.frame` lower to `stage::clock.*` references (ir-v1.md section 3.8). `useFrame` stays rejected (ADR-090). A prop that reads
  the clock is compiled once, by `ir::compile_frame_expr`, into a `FrameProgram` (a bounded stack program, at most 64 ops, every op
  total: a zero divisor, a negative root or a non-finite result is 0); clock-free subtrees are evaluated by the host and enter the
  program as one constant, so the IR int and float rules hold. `FrameRuntime::step` writes only changed values through
  `StageScene::set` and takes an op budget, so a slow frame skips the later bindings deterministically.
- **Both paths, one runtime.** The evaluator hookup (`tessera_stage_eval`, `element_tree_from_ir`) and the generated base build the
  same `stage::ElementNode` tree and call `stage::build_stage`; the differential test (`codegen_stage_emit` plus
  `codegen_stage_runtime`) compiles one TSX sample, then compares the canonical scene dump of the evaluated and the compiled side
  after the build and at three clocks, for two state values.
- **Generated code.** A component with a `<Stage>` gets `stage_scene_<k>()`, `stage_frames_<k>()`, `stage_declaration_<k>()` and
  `stage_diagnostics_<k>()` on its base. `apply_state()` rebuilds the tree and, when it differs from the last one, builds a fresh
  scene (a rejected tree keeps the previous scene and fills the diagnostics). The 2D box is a `View` with role `img`; a literal
  `alt` is mirrored to `aria-label`. Limit: a state change rebuilds the whole scene rather than writing one field of one handle
  (ADR-126 asks for the latter); the per-handle path needs the Stage host and is slice 4.

### 15.2 Findings on the three unverified backend details

Read from the RHI headers only (nothing was built on them and no backend was run), so these are facts about the interface, not
measurements of any backend:

- **Additive blend.** `BlendMode` has `None`, `Alpha`, `DualSource`, `DestinationIn`, `SourceOut` and `Xor`. There is no additive
  enumerator, so slice D1 needs one appended enumerator (fixed blend factors on Vulkan and WebGPU, like `SourceOut`); the per
  backend behavior is still to be verified when it is added.
- **Compute-written vertex buffer.** `BufferUsage` is a single enumerator per buffer (`Vertex`, `Index`, `Uniform`, `Staging`,
  `Readback`, `Storage`), not a flag set, so a buffer cannot be both `Storage` and `Vertex` through the current interface. D2
  therefore needs either combinable usages (an additive RHI step) or the documented copy from a storage buffer into a vertex buffer.
- **Id-buffer picking.** `TextureFormat` has only 8-bit unorm and sRGB formats, no integer target, and the readback path reads
  buffers and the swapchain, not an arbitrary target. An id pass would need an integer format and a target readback, or an RGBA8
  id encoding with blending off; none exists today. Picking stays on the CPU BVH, which is exact and is what Tier 0 uses.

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
- **Data layer scope (after V1).** Four gaps at once would be a second engine. They are ordered D0 to D3, each additive, each
  green alone; the columnar path (D0) carries the most visualization kinds and goes first.
- **Simulation determinism on GPU.** Compute kernels are tolerance-equivalent to the CPU reference, not bit-exact across GPUs;
  goldens come from the CPU reference and lavapipe, and a kernel that cannot be made reproducible enough stays a Tier 3 option.
- **Pressure to compute in expressions.** The data layer exists so heavy work has a home outside frame expressions (ADR-090).
- **Optional RHI capabilities** (additive blend, integer target and readback, timestamp queries) are verified per backend in the
  first slice that needs each; none blocks V1. What the interface lacks today is recorded in [15.2](#152-findings-on-the-three-unverified-backend-details).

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
  first slice that needs each; none blocks V1.

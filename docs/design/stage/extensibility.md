# Stage: extensibility plan, RHI needs and the data and simulation layer

Part of the [Stage system design](README.md) (sections 13).

## 13. Extensibility plan and RHI needs

The scene model (handles, SoA, domains, catalog, tiers) is built so each later feature is an addition at the edges. RHI
changes are known now and listed so none is a surprise ([ADR-049](../../../decisions/ADR-049-backend-extensibility.md): minor,
additive, default off).

### 13.1 Feature table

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
| Decals | catalog element | none |
| Lines, points, billboards, labels, 3D text | **pulled forward** into the data layer (section 13.2, gap c): wide screen-space lines and point sprites expanded in the vertex shader, text from an SDF atlas of the existing text stack | none (additive blend enumerator only if missing, see 13.2) |
| Columnar data path (points, instances, lines from typed arrays) | section 13.2, gap a | none (storage buffers); optional id-buffer picking needs an integer target and async readback (additive, later) |
| Dynamic geometry resource | section 13.2, gap b | none (vertex, index and storage buffers; compute exists since 1.16) |
| Simulation systems (force layout, particles, physics) | section 13.2, gap d: fixed-step systems in the developer class, a worker or an engine compute pass, snapshot at a frame boundary | none (compute and storage buffers) |
| Engine-provided generators (extrusion, lathe, terrain) | catalog elements writing dynamic geometry, listed as later | none |
| KTX2 textures, texture streaming | loader and cache keys; residency by projected size | none (compressed texture formats are a separate additive capability if the device supports them) |
| Physics engine | out of scope for the core: developer C++ or a package runs it as a simulation system (13.2, gap d) | none |
| Metal, D3D12 | same RHI mapping table as ADR-099 | each backend maps the same fields |

Rules that keep this true: the material table and draw ref are versioned records with reserved space; shaders are chosen by a
permutation id, never by a string at run time; no pass assumes a fixed number of attachments beyond the per-tier list; the
frame graph's pass list is data per tier, so a new pass is a new row and its resource declarations.

A declarative timeline (an element or hook that sequences tracks over scene time) may be considered later; it is not needed
now and not planned.

### 13.2 Data and simulation layer (after V1)

Not part of Stage V1. V1 is one scene node per object, which is right for tens to a few thousand objects. The owner listed
visualization kinds that need data-scale paths and engine-side generation. This section maps them onto Stage and specifies the
four gaps. Everything is **additive** (catalog elements, value types, resources; at most small optional RHI capabilities).
Tracked in [#1586](https://github.com/thnak/Tessera/issues/1586). Figures are design targets, not measurements.

**Constraints that stay.** No runtime shader language and no user shaders (shaders are the engine's offline permutations).
Frame expressions stay small and are not a place for computation ([ADR-090](../../../decisions/ADR-090-no-imperative-animation-apis.md),
section 4). Heavy computation comes only from (1) developer code in the developer class or a worker, (2) engine-provided
algorithms as catalog elements, or (3) engine compute passes. No physics engine in the core. Every cost is bounded by data and
by the grant, as in section 12.

#### 13.2.1 The visualization kinds and how they map

- **Geometric (data to geometry).** Bars, columns, ribbons, surfaces and heightfields built from a table. Repeated shapes
  (bars) are instances of one geometry with per-instance scale and color from columns (gap a); one-off shapes (a surface,
  a tube along a path) are a dynamic geometry resource written by developer code (gap b). Engine generators for extrusion, lathe
  and terrain are candidates (later).
- **Graph (relation networks).** Nodes are instanced shapes or point sprites from position, size and color columns; edges are
  screen-space lines from an index pair array into the same positions (gap a and c); labels only for selected or large nodes,
  within a label budget. Layout comes from a force-directed simulation system (gap d); Tier 0 shows a precomputed layout.
- **Physics-based (simulated systems).** Bodies, particles, cloth and fluids run as a simulation system (gap d) that publishes
  snapshots into columns, transforms of a bounded set of nodes or a dynamic geometry resource. The engine ships the interface and
  a small set of kernels; a physics library is developer code or a package.
- **Spatial (data laid out in 3D).** Scatter plots, point clouds, volumes sampled as points, map-like terrain with markers. The
  mapping from data to position, color and size is computed once in developer code or a bound expression of small size; the scene
  holds columns (gap a), axes, grid and labels (gap c), and picking by id over the arrays.
- **Procedural (algorithmic geometry and structure).** Terrain, trees, lattices, parametric surfaces and L-system-like
  structures: seeded, deterministic generators in developer code writing a dynamic geometry resource (gap b), later also
  engine-provided generators as catalog elements with parameters (extrusion, lathe, terrain), and compute-pass generation where a
  kernel exists.

#### 13.2.2 Gap a: a columnar data path

- **Landing place.** A new value type **`ColumnSet`**: named typed arrays (positions as float3, colors as RGBA8 or float4,
  sizes as float, ids as uint32, optional extra scalar columns for expressions of the catalog's shading modes), a length and a
  **version** per column. It is owned by a data resource registered by the developer class or fed by a service observable
  (ADR-122 channel); TSX holds only a reference. New catalog elements `<Points data size shape>`, `<InstancedField data
  geometry material>` (the V1 `<Instances>` gains a `data` prop in the same form) and `<LineField data indices>`. The scene
  stores one object per element, not per datum: the data lives in storage buffers read by instance or vertex index (points are
  quads expanded in the vertex shader from the vertex index, so there is no per-point vertex buffer).
- **Updates.** A column version change reports the dirty range or ranges; the upload is a **dirty-range copy** into a staging
  block (triple buffered so no copy waits on the GPU) in byte-budgeted slices like section 7.3; a frame never stalls waiting for a
  full upload, and a partially uploaded version is not drawn (the draw uses the last complete version).
- **Picking.** On the CPU by a bounding volume hierarchy or a uniform grid built over the position array by a worker and rebuilt
  on a version change (budgeted; used up to about 250,000 elements), tie order by distance then id. Above that, or for exact
  per-pixel picking, an **id buffer** pass (integer color target, then an asynchronous readback of the picked pixel) is a later
  additive RHI capability; neither is needed before the BVH path is measured.
- **Impact.** Catalog: new elements and props (catalog version bump). IR: one additive value type (a ColumnSet reference), no new
  node kind. RHI: none (storage buffers, indexed instanced draws from the ADR-126 fold-in).
- **Tier behaviour and budgets (design targets).**

| | Tier 0 | Tier 1 | Tier 2 | Tier 3 |
|---|---|---|---|---|
| Instances | CPU projection draws a deterministic stride-decimated subset up to 2,000 primitives, or the poster | 10,000 | 50,000 | 250,000 |
| Points | as above | 50,000 | 250,000 | 1,000,000 |
| Bytes per datum (position 12, color 4, size 4, id 4) | none on the GPU | 24 | 24 | 24 (1,000,000 points is 24 MiB, charged to the ledger category "instance data") |

Over a tier's count the data is decimated by a deterministic stride (never random) with a diagnostic, the same rule as section 6.5.
- **Tests.** Version and dirty-range bookkeeping; the copy stream through the null backend equals a full upload byte for byte;
  no partial version drawn; BVH pick equals brute force on random arrays; decimation determinism; budget refusal; validation
  fuzz of a ColumnSet (length mismatch, non-finite values, id overflow); zero steady-state allocation; lavapipe goldens of 10,000
  points and instances with a color ramp; scene dump equality between the evaluator and compiled paths.

#### 13.2.3 Gap b: a dynamic geometry resource

- **Landing place.** A **`DynamicGeometry`** resource in the geometry cache (section 7.1) keyed by resource id and **version**,
  with vertex and index counts, bounds and layout; the element `<DynamicGeometry source>` is used as the geometry child of a `Mesh`
  (this is the planned form of the `<BufferGeometry>` row of the ADR table). Producers: (1) developer code (the developer class
  or a worker task) writes through a bounded, validating **`GeometryWriter`** into a back block; (2) an **engine compute pass**
  writes a storage buffer for engine-provided generators (later: extrusion, lathe, terrain; and the simulation kernels of gap d).
- **Budget accounting.** Counted in the ledger as geometry; per resource vertex and index limits per tier (targets: 200,000
  vertices at Tier 1, 1,000,000 at Tier 2, 4,000,000 at Tier 3); the back block counts too, so a double buffer is twice the bytes
  and is reflected in the budget check. A request over budget keeps the previous version and raises a typed error.
- **Cache invalidation.** Keyed by (id, version), not by a content hash (hashing megabytes per update would cost more than the
  upload). A new version becomes current at a frame boundary; the old version is retired after frames in flight; bounds and the
  picking structure are refreshed with the version (geometry domain).
- **Non-blocking upload.** Producers run off the UI thread; the upload is sliced by bytes and time; if a version is late the scene
  keeps drawing the previous one and a counter records the miss. The vertex shader reads vertices from the storage buffer by
  vertex index when a compute-written buffer cannot also be a vertex buffer on a backend (verify per backend in the first slice).
- **Impact.** Catalog: one element and a **GeometryResource** value type reference (same additive value-type family as
  ColumnSet). IR: no new node kind. RHI: none beyond 1.27 and the compute path (1.16).
- **Tier behaviour.** Tier 0 draws a CPU copy only if the producer keeps one (opt-in, decimated to 2,000 triangles) or shows the
  poster. Tier 1 accepts CPU producers only (no compute generators); Tier 2 and 3 may use engine compute generators. Larger
  results are simplified by the producer's own LOD hint or refused.
- **Tests.** Atomic version swap under interleaved updates (golden never shows a mixed version); budget refusal keeps the previous
  version; invalidation and retirement counts; writer validation fuzz (indices past the vertex count, non-finite positions,
  oversized counts); an engine generator's compute output against its CPU reference within a stated tolerance; device-loss recovery
  from the producer's re-supply or a retained CPU copy; allocation-free steady state.

#### 13.2.4 Gap c: lines, points and labels (pulled forward from "later")

- **Landing place.** Catalog elements `<Line>` and `<LineSegments>` (width in pixels or world units, caps and joins, dashes
  later), `<Points>` (shared with gap a, size in pixels or world with attenuation, circle, square or textured shapes), `<Billboard>`,
  `<Label>` and `<Text3D>`. **Wide, screen-space lines** are quads expanded in the vertex shader from segment endpoints in a
  storage buffer (the RHI line topology of 1.27 stays for one-pixel debug lines); **point sprites** are expanded from the vertex
  index; **labels** are glyph quads from an **SDF atlas** built by the existing text stack (an additive mode of
  `src/ui/text/render`), with anchor, screen-space size, optional depth occlusion and a bounded count. A `<Billboard>` with 2D
  children (an overlay anchored to a 3D point, reusing the 2D tree) stays for a handful of items; labels are quads, not 2D nodes,
  because 2D nodes do not scale to thousands.
- **Depth sorting for transparency.** Tier 1: no sorting; only order-independent modes are allowed (additive, alpha-tested,
  opaque), declared on the element. Tier 2: sort by coarse chunks of the array (buckets by view depth, drawn back to front).
  Tier 3: per-element sort by a GPU key sort on a compute pass. A transparent element that asks for a mode its tier lacks
  degrades to the allowed mode with a diagnostic, monotone as in section 6.3.
- **Impact.** Catalog elements and props. RHI: none; an additive (or premultiplied) blend mode is one additive enumerator only if
  it is not already present (ADR-099 lists the premultiplied composite as a follow-up); verify in the first slice.
- **Budgets (design targets).** Line segments 20,000 / 100,000 / 500,000 and labels 64 / 256 / 1,024 at Tiers 1 / 2 / 3; points as
  in gap a. Tier 0: lines drawn by the CPU projection (2D paths, within the 2,000 primitive cap) and labels drawn as 2D text.
- **Tests.** The quad expansion math against a CPU reference (exact), line width invariance under resize and scale, cap and join
  goldens, label layout determinism with the manual clock and a fixed font set, glyph atlas budget and eviction, sort-order tests
  per tier, label text feeding the accessibility part list (bounded at 64 entries, section 10), a lavapipe golden of a graph of
  500 nodes with edges and labels.

#### 13.2.5 Gap d: a deterministic simulation system interface

- **Landing place.** A C++ interface **`StageSystem`** registered with the host (and with `StageHandle`) under a name; a Stage
  references it with a catalog element `<System name params>`. A system owns its state and runs a **fixed step** with a seeded
  generator, in one of three places: the developer class on the UI thread (only under a small per-step cost declared and
  enforced), a worker (an async runtime task in the Stage's task scope, cancelled on dormancy), or an **engine compute pass**
  (engine-provided kernels such as a particle integrator and a force-directed layout; fixed operation order so results are
  reproducible, compared with a CPU reference by tolerance, not bit-exact across GPUs).
- **Snapshot at a frame boundary.** A step writes into a double buffer; a completed step publishes an immutable **snapshot**
  with a version; the scene copies the latest snapshot into ColumnSets, transforms of a bounded node set or a dynamic geometry
  resource at the frame boundary, so the scene never sees a half-stepped state. Steps per frame are capped (a catch-up bound);
  beyond it simulation time lags and a counter records it, never a spiral.
- **Bounds on per-step cost.** The grant and the tier set the maximum entities, steps per frame and microseconds per step
  (targets: 5,000 / 20,000 / 100,000 entities at Tiers 1 / 2 / 3 for CPU or worker systems with simple pair rules and a spatial
  grid; compute kernels above that at Tier 3). Over budget: the step is skipped and counted; after consecutive misses the system is
  demoted (entity decimation hint, then paused with a diagnostic). Time never comes from a wall clock.
- **Tier 0 fallback.** A precomputed layout (a ColumnSet shipped as an asset, or produced at mount by a bounded settle run of N
  steps in a worker) or the poster; the Stage is static at Tier 0 and under reduced motion the system runs to its settled state
  off-screen and shows that state without animation. Tier 1 runs CPU systems only (entity cap); Tier 2 adds workers; Tier 3 adds
  compute kernels.
- **Generative UI.** A model never supplies system code. It may select registered or engine-provided systems by catalog element
  with parameters inside the grant; the host registers developer systems.
- **Impact.** Catalog: one element. IR: none beyond the element (systems are registered by name). RHI: none (compute exists; a
  timestamp-query capability helps measurement and stays optional).
- **Tests.** Determinism (the same seed and step count give the same snapshot hash, run twice and across ISA tiers for CPU
  systems); snapshot atomicity under a slow worker; the catch-up cap; budget demotion on the manual clock; cancel on dormancy and
  state kept; reduced-motion settled layout; compute kernel against its CPU reference within tolerance; the Tier 0 precomputed
  golden; snapshot validation through the ColumnSet validator (a system's output is untrusted).

Delivery slices for this layer are in [delivery.md](delivery.md) (slices D0 to D3).

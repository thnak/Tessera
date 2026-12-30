# Stage: system design for a tiered 3D scene component

Status: design for [ADR-126](../../../decisions/ADR-126-stage-3d-scene-component.md) (Accepted 2026-12-30; owner decisions of
2026-12-10 recorded). The GPU tiers and host integration are tracked on
[#1907](https://github.com/thnak/Tessera/issues/1907). Slice 0, the catalog and builder of slice 1 and the Tier 0 half of slice 2 are implemented
([delivery.md section 15.1](delivery.md#151-status-of-the-implementation)); everything else, including every GPU tier, is
design only. Figures marked **target** are design targets to be confirmed by the
benchmarks of the slices in section 15, not measurements. The decision, the three.js mapping table and the owner decisions are
in the ADR; these parts carry the system design. Section numbers are stable across the parts.

Terms: a **Stage** is one 3D scene in a 2D box; a **tier** is a Stage fidelity level 0 to 3 (not the ISA tier of
[ADR-119](../../../decisions/ADR-119-platform-and-hardware-capabilities.md)); a **handle** is a generation-checked index;
**SoA** is structure of arrays; **AABB** is an axis-aligned bounding box; **PBR** is physically based rendering; **IBL** is
image-based lighting; **MSAA** is multisample anti-aliasing; the **RHI** is the render hardware interface
([gpu/rhi.md](../gpu/rhi.md)); a **golden** is a deterministic reference image
([ADR-009](../../../decisions/ADR-009-deterministic-headless-golden-tests.md)).

## Parts

| Part | Sections |
|---|---|
| [scene-and-elements.md](scene-and-elements.md) | 1 goals and the relation to Viewer3D; 2 scene representation (handles, SoA, dirty domains, relation to the 2D graph); 3 element model, IR kinds, one runtime, state bindings, handlers |
| [expressions-and-pipeline.md](expressions-and-pipeline.md) | 4 frame expressions and the clock; 5 render pipeline, frame graph, lighting, batching, culling |
| [tiers-and-resources.md](tiers-and-resources.md) | 6 tiers (table, selection, equivalence, Tier 0, simplification); 7 resources (caches, budgets, streaming) |
| [runtime.md](runtime.md) | 8 power, pacing, dormancy; 9 input; 10 accessibility; 11 determinism and goldens; 12 generative UI and security |
| [extensibility.md](extensibility.md) | 13 extensibility and RHI needs; 13.2 the data and simulation layer after V1 (columnar data, dynamic geometry, lines, points and labels, simulation systems) |
| [delivery.md](delivery.md) | 14 parity, testing, performance engineering; 15 delivery plan; 16 comparison with three.js, react-three-fiber and Babylon.js; 17 risks |

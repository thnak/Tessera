# Stage: frame expressions and render pipeline

Part of the [Stage system design](README.md) (sections 4 and 5).

## 4. Frame expressions and the clock

Time is the only per-frame input the scene needs in the declarative model; it enters as a signal.

- `useStageClock()` returns a **clock signal** valid inside the component that renders a `Stage`: `elapsed` (seconds of
  scene time), `delta` (the fixed step), `frame` (a counter). It is a typed value, not a callback and not a subscription the
  author manages. Scene time advances on the **fixed step** of the runtime loop ([ADR-019](../../../decisions/ADR-019-power-aware-runtime.md),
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
a tight loop over a contiguous program array, no allocation, and it is total: a malformed program (one that underflows or
overflows the 64-entry stack, which validation refuses) evaluates to 0 instead of indexing outside the stack, because the
builder evaluates initial values before it reports the validation diagnostic. An over-budget Stage evaluates programs in slot order until the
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
([ADR-126](../../../decisions/ADR-126-stage-3d-scene-component.md) alternatives). One uber shader per tier family is compiled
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

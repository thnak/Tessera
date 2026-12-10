# Tessera IR v1: Stage nodes

Status: normative, part of [`ir-v1.md`](ir-v1.md) (split out to keep that file under the documentation size limit; section numbering is unchanged).

## 3.8 Stage nodes (additive, ADR-126)

A `Stage` node is the declarative 3D scene element ([ADR-126](../../decisions/ADR-126-stage-3d-scene-component.md),
[`design/stage/`](../design/stage/README.md)). It is an ordinary 2D box (a `View` to the scene, with the
usual `style`, `id`, `className`, `aria-*`) whose `children` are `Stage3D` nodes: data of the scene, never scene nodes.

```json
{ "kind": "Stage", "id": "node::2", "uiId": "123456789012345678",
  "props": { "alt": { "kind": "ref", "id": "prop::title" }, "maxTier": "high" },
  "children": [
    { "kind": "Stage3D", "element": "Group", "id": "node::3", "uiId": "223456789012345678",
      "props": { "rotation": { "kind": "array", "items": [ 0, { "kind": "binary", "op": "*",
                 "left": { "kind": "ref", "id": "stage::clock.elapsed" }, "right": 0.4 }, 0 ] } },
      "children": [] } ] }
```

- A `Stage3D` names one catalog element in `element` (`Group`, `Mesh`, `BoxGeometry`, `StandardMaterial`,
  `DirectionalLight`, `PerspectiveCamera`, `TierGate`, ...). `props` are the catalog props of that element: numbers,
  booleans, text and tier names as literals or pure Expressions, vectors as an `array` of numbers. Colors are
  literal strings. It has no `style`, `text`, `key`, `events`, `condition`, `loop`, `fallback` or `itemTemplate`
  (events, refs, conditional and list children of 3D elements are deferred to the Stage host, ADR-126 slice 4).
- Nesting: a `Stage` has `Stage3D` children only, a `Stage3D` is a child of a `Stage` or `Stage3D` only, a `Stage` is
  not inside a `Stage`, a loop template or a conditional branch. Which child an element accepts is the catalog's table
  and is enforced by the front end and by `stage::build_stage`. Any shape violation is `TESSERA_IR_STAGE`.
- **Clock reads.** `stage::clock.elapsed`, `stage::clock.delta` and `stage::clock.frame` are the only references
  into the Stage clock ([`design/stage/expressions-and-pipeline.md`](../design/stage/expressions-and-pipeline.md)
  section 4). They are legal only inside the props of a `Stage3D` (`TESSERA_IR_STAGE_CLOCK` elsewhere, or for any other
  field). A prop that reads the clock is a **frame expression**: pure arithmetic over the clock, state and constants
  with at most 64 operations per component (a clock-free subtree counts as one constant), using the unary and binary
  operators, the conditional and the calls `abs min max clamp floor ceil sin cos tan sqrt pow mix smoothstep mod`
  (the latter eight are legal in an expression only inside a Stage3D prop). It may only drive a numeric field of a
  transform, `visible`, a light `intensity`, or `metalness`/`roughness`. Violations are `TESSERA_IR_STAGE_FRAME`.
- A `Stage` carries the catalog props of the Stage root (`alt`, `description`, `minTier`, `maxTier`,
  `preferredTier`, `background`) next to its box props; `alt` is required by the front end (`TESSERA_STAGE_ALT`).
- Additive: two new kinds, one new reference namespace (`stage::`) and no new field, so `irVersion` stays `1`
  (section 12) and a module without a `Stage` writes the same bytes as before (`tests/golden/ir/stage.json`
  is the one golden that has them).

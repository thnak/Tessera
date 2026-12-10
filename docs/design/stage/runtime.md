# Stage: runtime concerns: power, input, accessibility, determinism, generative UI, security

Part of the [Stage system design](README.md) (sections 8 to 12).

## 8. Power, pacing and dormancy

- **Render on demand.** The Stage records only when a domain is dirty (section 2.2). The runtime loop's pacer
  ([ADR-019](../../../decisions/ADR-019-power-aware-runtime.md)) sleeps otherwise; a static Stage in a static page produces zero
  presents, asserted by a test with the manual clock.
- **Clock-driven Stages** request frames at the tier cap only while visible. The window runs one pacer, and a **window-wide
  cap** limits continuously animating Stages (default 2, the largest visible area first); the rest render at half rate, then
  at a quarter, so ten animated Stages do not take ten times the GPU.
- **Off-screen.** A Stage in a parked subtree or outside the dormancy margin ([ADR-087](../../../decisions/ADR-087-dormant-subtrees-and-windowing.md))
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
  model where the engine implements it (otherwise the gesture recognizers of [input.md](../input.md) arbitrate; confirm in slice 4).
  An author can opt into `gesture="capture"` for a full-bleed Stage. Keyboard focus enters the Stage only when controls exist.

## 10. Accessibility

Normative rules live in [accessibility-v1](../../specs/accessibility-v1.md); the Stage-specific ones:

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

A model writes TSX in the Stage subset ([ADR-122](../../../decisions/ADR-122-generative-ui-sandbox.md)). The grant carries a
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
- The spike numbers of [genui-spike.md](../genui-spike.md) apply to the TSX pipeline; the Stage adds scene build time per object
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

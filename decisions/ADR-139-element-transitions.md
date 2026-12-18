# ADR-139: Element transitions in V1: `AnimatePresence` and `SharedElement` lower from TSX, commit state first, animate paint only, and stay bounded

- Status: Accepted
- Date: 2026-12-15
- Area: animation
- Issues: #1794
- Evidence: Accepted (owner, 2026-12-15); only the existing view-transition state machine is reused ([view_transition.cpp](../src/ui/animation/view_transition.cpp)); the Element transition lowering/runtime work is pending.
- Related: [ADR-035](ADR-035-view-transitions.md) (view transitions; "state commits first"),
  [ADR-019](ADR-019-power-aware-runtime.md) (idle afterwards),
  [ADR-022](ADR-022-diagnostics-and-profiling.md) (diagnostics),
  [ADR-034](ADR-034-interaction-and-overscroll-animation.md) (interaction animation),
  [ADR-080](ADR-080-conditional-instance-keeps-state.md) (a conditional instance keeps its state),
  [ADR-090](ADR-090-no-imperative-animation-apis.md) (no imperative animation API),
  [`element-transitions-v1.md`](../docs/specs/element-transitions-v1.md) (the normative spec),
  [`view-transitions-v1.md`](../docs/specs/view-transitions-v1.md),
  [`animation-v1.md`](../docs/specs/animation-v1.md),
  [`navigation-v1.md`](../docs/specs/navigation-v1.md), [`ir-v1.md`](../docs/specs/ir-v1.md),
  [animation runtime](../docs/design/animation-runtime/README.md), issue #1794
- Terms: as in `element-transitions-v1.md` (presence, exiting node, shared element, name, group,
  snapshot, FLIP).
- History: Accepted (owner, 2026-12-15). Previously proposed (2026-12-15; owner review pending). It records the owner decisions of 2026-11-13 in [`element-transitions-v1.md`](../docs/specs/element-transitions-v1.md) section 12, which that spec said would get an ADR once its open questions were answered, and the owner decision of 2026-12-15 (#1794) that the feature is **V1**. Nothing is implemented beyond the view-transition state machine and pseudo-tree model it builds on.

## Context

Enter/exit animation and shared-element ("hero") transitions are the two motion features React
ports reach for most (Framer Motion's `AnimatePresence` and `layoutId`, the View Transitions API's
`view-transition-name`). Tessera has neither: a false condition detaches a node at once, and
[`view-transitions-v1.md`](../docs/specs/view-transitions-v1.md) is window-wide only, with "no
per-element `view-transition-name`" in its section 1 and in ADR-035's alternatives.

`element-transitions-v1.md` specifies both features. Its status said "ships after V1", while its
decisions (2026-11-13) follow the rule "nothing that makes the framework look unfinished is deferred
past V1", and it already makes shared elements the `Navigator` default. The owner resolved the
contradiction on 2026-12-15: the feature is V1.

The constraints are the ones every Tessera motion feature has: no JavaScript runtime and no
imperative animation API (ADR-024, ADR-090), deterministic output on the simulation clock, idle at
zero presents afterwards (ADR-019), and no behavior that depends on an animation having run.

## Decision

### 1. Both features lower from TSX; developer C++ never sees them

`AnimatePresence` is a library component the compiler recognizes. It has no box and marks each
direct child that carries a static condition or a keyed loop as presence-controlled. The IR gains
an additive optional node field `presence: {layout, initial}` on a node with `condition` or `loop`;
`irVersion` stays `1`. Codegen emits the presence state machine (Absent, Entering, Present, Exiting)
in place of the destroy-on-false step. `SharedElement` is library sugar over the CSS property
`view-transition-name`, which intrinsic elements also accept as the `viewTransitionName` attribute.
Developer classes only see the final tree.

### 2. State commits first; animation is paint (ADR-035's rule, extended)

The new UI owns input, focus, semantics and automation ids at the commit. An exiting node is drawn
but not hit-testable, focusable or exposed to accessibility. Removing every animation (reduced
motion, low power, a budget skip) leaves the same final tree, focus, semantics and ids.

### 3. The six decisions of 2026-11-13

1. **Sibling reflow:** position FLIP, automatic inside `AnimatePresence` and also for keyed
   reorders, plus a bounded size animation (`layout-animation: none | position | size | all`).
   This opens the layout-property animation `animation-v1` had deferred, limited to the nodes and
   budgets of spec section 3.7: position FLIP is a paint-only `translate`; size animation re-lays
   out at most `layoutAnimationMaxNodes` per tick, and a node over the budget snaps to its final
   size (`TESSERA_ANIM_LAYOUT_BUDGET`).
2. **`mode="wait"` is a visual wait.** The new child is created at the commit (state, effects and
   bindings live at once) and painted hidden until the old one has left; `wait` forces
   `layout="pop"`, and a presence whose children are not alternatives falls back to `sync` with
   `TESSERA_PRESENCE_WAIT`.
3. **Shared images fit with `view-transition-fit`**: `auto` means `cover` for `Image` and `fill`
   otherwise.
4. **Ancestor clips:** `view-transition-clip: none | common-ancestor`, default `none`.
5. **Names** come from an attribute expression (a loop child builds one from its key) or, in a
   stylesheet, a literal or `var()`. A duplicate name in one snapshot is
   `TESSERA_VT_DUPLICATE_NAME` and neither node takes part.
6. **`Navigator` pairs shared elements by default** on push, pop and replace; `sharedElements={false}`
   on the `Navigator` and `"sharedElements": false` on a route turn it off. Outside a navigation,
   names pair only inside `startViewTransition`; a plain state change never pairs them.

### 4. Bounded, deterministic, idle afterwards

Exiting nodes per presence, the exit duration, shared elements per transition, snapshot bytes and
nodes laid out per tick are capped by `runtime-config-v1` keys (`presenceMaxExiting`,
`presenceExitTimeoutMs`, `viewTransitionMaxSharedElements`, the shared `viewTransitionMaxMb`,
`layoutAnimationMaxNodes`). Exceeding a cap degrades to an instant change plus a diagnostic, never
an error. Progress comes from the simulation clock. When the last exit or group finishes, nothing is
scheduled and no present follows. Snapshots come from the framework texture pool; there is no
per-frame allocation.

### 5. One animation per change

A presence change made inside a `startViewTransition` update does not also run `:entering` or
`:exiting`: the view transition draws it. Size, DPI, visibility and fold changes that skip a view
transition also end every shared group and remove exiting nodes at once.

### 6. V1, and what it pulls in

Element transitions are V1. `SharedElement` composes through the view-transition compositor (texture
capture of old and new images, compose pass), which `view-transitions-v1.md` section 12 lists as not
implemented; that compositor is therefore V1 work too, and `AnimatePresence` (which needs no
snapshot) lands first.

## Consequences

- Positive: the two most-used React motion patterns port without a JavaScript runtime; one paint-only
  model covers enter/exit, reorder and hero transitions; the `Navigator` gets shared elements by
  default; reduced motion and low power need no special code path in apps.
- Negative: V1 grows by the presence state machine, the layout-animation property, and the
  view-transition compositor. Exiting nodes keep scene nodes and bindings alive for up to
  `presenceExitTimeoutMs`, which every subsystem that walks the scene (hit testing, semantics,
  automation) must skip.
- Risk: size animation is the first layout-property animation; its per-tick budget is what keeps it
  from turning a list reorder into repeated full layouts, and the budget's defaults need measuring.

## Alternatives considered

- **Post-V1, as the spec's status said**: contradicts the spec's own decision rule and leaves the
  `Navigator` default unimplementable; rejected by the owner on 2026-12-15.
- **An imperative API (`el.animate()`, exit callbacks that remove the node)**: rejected by ADR-090,
  and it would make the final tree depend on a callback having run.
- **Keep the node until developer code removes it** (Framer's `onExitComplete` as the remover):
  breaks "state commits first" and puts animation into developer C++.
- **Shared elements by matching component identity (`layoutId` semantics)**: identity does not
  survive a route change in a compiled tree; CSS `view-transition-name` is the web standard and
  pairs across screens.
- **Animate layout properties freely**: an unbounded re-layout per tick; replaced by FLIP for
  position and a budgeted size animation.

## Follow-up

- `element-transitions-v1.md`: status line to V1 (done with this ADR); section 12 points here.
- Implementation issues, in order: `presence` IR field and the codegen state machine; `:entering` /
  `:exiting` styling and caps; position FLIP and `layout-animation`; budgeted size animation;
  view-transition compositor (capture and compose); shared-element pairing, `view-transition-fit`
  and `view-transition-clip`; `Navigator` default and opt-outs; diagnostics and goldens of spec
  section 11.
- `view-transitions-v1.md` section 1: the per-element limit is lifted by `element-transitions-v1`
  (already stated there); no change of ADR-035's status.

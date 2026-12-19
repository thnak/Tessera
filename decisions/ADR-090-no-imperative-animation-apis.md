# ADR-090: No imperative browser timing or animation API

- Status: Implemented
- Date: 2026-12-05
- Area: animation
- Issues: #604, #1313, #1314, #1315, #1316
- Evidence: [emit_environment.cpp](../src/compiler/codegen/src/hooks/emit_environment.cpp) and the analyzer rules reject imperative timing APIs while `useReducedMotion()` is a V1 hook.
- Related: [ADR-019](ADR-019-power-aware-runtime.md) (static UI idles with zero presents),
  [ADR-024](ADR-024-native-first-boundaries.md) (no JS/React runtime in production),
  [ADR-028](ADR-028-custom-native-elements.md) (custom native elements),
  [ADR-034](ADR-034-interaction-and-overscroll-animation.md),
  [ADR-035](ADR-035-view-transitions.md), [ADR-041](ADR-041-layout-observation.md),
  [ADR-058](ADR-058-react-vite-port-compatibility-tiers.md) (port tiers),
  [animation-v1.md](../docs/specs/animation-v1.md),
  [react-core-coverage.md](../docs/reference/react-core-coverage.md); issues #1315 (diagnostics),
  #1314 (view transitions), #1313 (animation remainder), #1316 (`useReducedMotion`), #604 (motion package).
- Terms: an **imperative timing API** is a call that lets app code choose when work runs or drive a
  value frame by frame (`requestAnimationFrame`, `Element.animate()`). A **declarative** animation is
  one the stylesheet or a typed value describes and the runtime samples on its fixed-step clock.

## Context

Web authors expect `requestAnimationFrame`, the Web Animations API, `useAnimationFrame`-style hooks and
`setTimeout` loops. Tessera has none of them, and the specs never said so in one place:
`react-core-coverage.md` only says "Browser APIs: there is none". The engine already owns time: a
fixed-step loop, a render-on-demand pacer, an animation runtime that samples `@keyframes`,
transitions and springs, and `prefers-reduced-motion` clamping. `requestAnimationFrame` exists only in
the web host, where one callback runs one `RuntimeLoop` step ([ADR-046](ADR-046-web-target-for-demos.md)).

## Decision

1. **Rejected, with a diagnostic that names the replacement** (#1315):
   - `requestAnimationFrame`, `cancelAnimationFrame`, `requestIdleCallback`;
   - `setTimeout` and `setInterval` used to drive an animation;
   - `Element.animate()`, `getAnimations()` and the `Animation` object;
   - a per-frame app hook (`useAnimationFrame`, `useFrame`, `useTick`).

   Reasons: an app-owned frame callback keeps the loop awake and breaks "a static UI idles with zero
   presents" ([ADR-019](ADR-019-power-aware-runtime.md)); it needs a JS runtime or a native callback
   that can run arbitrary code at frame rate ([ADR-024](ADR-024-native-first-boundaries.md)); app code
   on the frame path allocates and blocks; and a value the runtime does not know about cannot be
   paused, clamped for reduced motion, skipped by a view transition, damage-tracked or tested with
   the `ManualClock`.
2. **The replacement is declarative:** CSS `transition` and `@keyframes`; `useAnimatedValue` for a
   value that code sets (tween or spring); `startViewTransition` for a window-wide change
   ([ADR-035](ADR-035-view-transitions.md), the only animation call whose update function the
   compiler accepts); `onSizeChange` instead of `ResizeObserver`
   ([ADR-041](ADR-041-layout-observation.md)); `@media` and `@container` instead of `matchMedia`.
   A declarative per-frame **signal** is not a callback: `useStageClock()` ([ADR-126](ADR-126-stage-3d-scene-component.md))
   returns `elapsed`, `delta` and `frame` that only a bounded, pure prop expression of a `Stage` element may read (at most
   64 ops, no closures, no app code on the frame path). The runtime owns the loop, so pause, reduced motion and idle still hold.
   `useFrame` stays rejected.
3. **Per-frame drawing** that CSS cannot express (a game view, a custom chart) is a custom native
   element ([ADR-028](ADR-028-custom-native-elements.md)): C++ the developer owns, driven by the same
   fixed-step loop, with the same idle and reduced-motion rules.
4. **`useReducedMotion()` is a V1 hook** (the owner added it on 2026-12-05, reversing the first draft of this
   ADR). It is read-only, returns a `bool` and reads `MediaContext::prefers_reduced_motion`, the value
   `@media (prefers-reduced-motion: reduce)` and the runtime's clamp already read, so there is one
   source of truth. It is for a component that picks another layout or drops a decorative element; it
   does not replace the clamp. Implementation: #1316.
5. **The web host keeps `requestAnimationFrame` internal.** It is the browser's way to run the loop
   and is never exposed to app code.
6. **Not decided here:** `animation-composition`, `transition-behavior`, `@starting-style`,
   `offset-path` and other CSS features are tracked in #1313.

## Consequences

- A port from React fails early with a message such as "use a CSS transition or `useAnimatedValue`",
  not `TESSERA_REACT_UNKNOWN_HOOK` or an unknown identifier (#1315); `port-check` (#546) reports the
  same status.
- Anything an author cannot write declaratively has one escape hatch (decision 3), not several.
- Animation stays testable on the deterministic clock, which keeps lavapipe goldens possible (#1312).

## Alternatives

- **Provide `requestAnimationFrame` as a handler-body call.** Rejected: decision 1 reasons; also the
  handler body is native C++ (jsx-subset section 9.3), so it would be a second frame loop beside the
  runtime's.
- **Implement the Web Animations API over the runtime.** Rejected for V1: a large surface (timelines,
  effects, composite order) for a programming style the framework avoids; the CSS and
  `useAnimatedValue` paths cover the same needs. Revisit with the motion package if real ports need it.
- **Add `useAnimationFrame` that only runs while a value is animating.** Rejected: the runtime already
  knows when a value animates; app code gains nothing and loses idle, pause and clamp guarantees.

## Follow-up

#1315 diagnostics and `react-core-coverage.md` rows; #1316 `useReducedMotion`; #604 motion package (spring-like helpers over the existing runtime).

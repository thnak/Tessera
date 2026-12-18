# ADR-135: A declarative motion timeline for animated figures

- Status: Implemented
- Date: 2026-12-11
- Area: animation
- Issues: none
- Evidence: [timeline.cpp](../src/ui/animation/timeline.cpp), [motion_path.cpp](../src/ui/animation/motion_path.cpp), [timeline_player.cpp](../src/ui/animation/timeline_player.cpp) and the flow-figure hosts implement the motion timeline and its slices.
- Related: [ADR-017](ADR-017-input-and-fixed-step-runtime.md) (fixed-step runtime), [ADR-018](ADR-018-dirty-rendering-and-frame-pacing.md) (dirty rendering and frame pacing), [ADR-024](ADR-024-native-first-boundaries.md) (native-first boundaries), [ADR-028](ADR-028-custom-native-elements.md) (custom native elements), [ADR-036](ADR-036-own-jsx-frontend-and-react-like-model.md) (own JSX front end), [ADR-040](ADR-040-generated-base-and-developer-class.md) (generated base and developer class), [ADR-090](ADR-090-no-imperative-animation-apis.md) (no imperative animation APIs)
- History: Proposed (direction chosen; the timeline core, motion path, player and TSX surface are not implemented)

## Context

Animated explanatory figures are a recurring need: flow diagrams, pipelines, schedules, architecture
sketches in docs, onboarding and dashboards. Today an app animates them with CSS
`transition`/`@keyframes` on computed style, with `useAnimatedValue` for one scalar, or by writing a
custom native element ([ADR-028](ADR-028-custom-native-elements.md)) that draws every frame.

Those tools do not compose. There is no shared clock across a group of tracks, no sequencing or
stagger, no motion along a path, no seek to a deterministic frame, and no way to author a whole
figure as data. A developer who wants a coordinated figure ends up reimplementing time envelopes,
path sampling, pause/play, ARIA and reduced-motion handling inside a custom element, so every app
gets a slightly different, slightly wrong version.

Tessera has no general-purpose JS engine, and
[ADR-090](ADR-090-no-imperative-animation-apis.md) rejects per-frame app hooks and imperative timing
APIs in TSX. A `render(t)` callback authored in TSX is therefore not an option: authoring must be
declarative data lowered at build time ([ADR-036](ADR-036-own-jsx-frontend-and-react-like-model.md),
[ADR-040](ADR-040-generated-base-and-developer-class.md)), with C++ as the escape hatch.

The building blocks already exist: `AnimationRuntime` samples style animations on the fixed step
with pause/resume, retained fills and reduced motion; `AnimatedScalar` tweens or springs one value;
`ChartTween` interpolates chart records deterministically; `Easing` covers CSS easings; the path
model has move/line/quad/cubic segments; custom elements have a `continuous` rendering mode. What is
missing is the **composition layer** between them.

## Decision

1. **Add a motion timeline to the animation library.** `ui::animation::Timeline` (public header)
   owns a duration, a hold, an optional loop and rate, and a set of tracks and cues. A `ScalarTrack`
   is a time range, a from/to value and an easing; a cue fires a callback at a time boundary; a
   stagger helper schedules the same track shape over many windows. `tick(dt)` is explicit and
   fixed-step, `seek(t)` sets time directly, and `sample(track)` returns the interpolated value.
2. **Add motion-path sampling.** `MotionPath` wraps the existing path segments, computes
   arc length once, and returns a point at a progress value plus a dash offset for stroke reveal.
   This is the `getPointAtLength` and `stroke-dashoffset` pair every hand-written figure reinvents.
3. **Timeline output is plain values.** Samples are consumed by a figure painter or a custom
   element; they are written into `ComputedStyle` only when a track explicitly targets a style
   property. The timeline does not replace `AnimationRuntime`, it feeds it.
4. **TSX authoring is declarative data only.** Figure components in `tessera-ui` take static
   props (nodes, edges, tasks, cues, duration, hold) made of literals or pure numeric expressions.
   The compiler lowers them to C++ builder calls. There is no per-frame callback, no
   `requestAnimationFrame` and no JS in the figure.
5. **The escape hatch is a C++ custom element.** A developer class deriving from a library figure
   base implements `build()` and reads the timeline frame in `on_render()`. The base owns mounting,
   ticking, the pause button and its ARIA state, reduced-motion poster behavior, rebuild on resize
   or font load, and visibility-based pausing.
6. **The library ships composable primitives, not one fixed figure:** `fade`, `draw`, `along`,
   `stagger`, `sequence`, `highlight`, `caption`, `ring` and `spring`. Developers compose them
   instead of writing envelopes.
7. **Determinism, power and tests are part of the contract.** The timeline never reads a clock;
   `seek(t)` renders any frame for a golden test; only a playing timeline requests frames from
   `RuntimeLoop`; reduced motion renders the poster frame; a paused or hidden figure sleeps.
8. **Reuse, do not fork.** Easing, spring integration and the fixed-step clock come from the
   existing animation modules. This ADR adds the missing timer/sequence/path layer, not a second
   animation system.

## Consequences

- Figure authors declare data; pause behavior, ARIA, reduced motion and determinism are consistent
  across apps instead of re-implemented each time.
- New public API surface and a TSX lowering surface to maintain, with docs, goldens and a public
  API baseline update.
- The timeline is not a scripting engine: arbitrary per-figure logic stays in C++ custom
  elements, where it can be reviewed and tested.
- Two animation consumers now share the fixed-step clock. Ordering must be specified: timeline
  samples are produced before paint, in the same phase as style samples.
- Seek makes frame-level golden tests cheap, but every track must be a pure function of time; an
  envelope that depends on previous frames is not allowed in the library.

## Alternatives

- **CSS keyframes and transitions only:** rejected. No grouped clock, no path motion, no stagger
  across many elements, no seek.
- **Per-frame callbacks in TSX:** rejected by
  [ADR-090](ADR-090-no-imperative-animation-apis.md), and Tessera has no JS engine to run them.
- **Embed a JS engine for figure scripts:** rejected
  ([ADR-024](ADR-024-native-first-boundaries.md)); size, security and determinism cost for a
  feature that fits a declarative model.
- **Extend `ChartTween`:** rejected as the general answer. It interpolates chart records (rects,
  points, angles), not general figure channels and cues.
- **One prebuilt figure component:** rejected as too narrow. The library provides primitives and
  declarative components; a figure is data.
- **Do nothing; let each app hand-roll a custom element:** rejected. It duplicates envelopes, path
  sampling, pause and accessibility, and produces inconsistent behavior.

## Follow-up

- Implement `Timeline`, envelope helpers and unit tests as pure code.
- Implement `MotionPath` (arc length, point at progress, dash offset) with tests on flattened paths.
- Integrate the player with the `RuntimeLoop` wake bridge, pause/seek and reduced motion.
- Add the figure base for custom elements, one sample figure and golden frames at fixed times.
- Lower the declarative TSX surface (`<FlowFigure>`, `<Task>`, `<Cue>`) to the C++ builder and ship
  the first `tessera-ui` figure components.
- Write the design note under `docs/design/` and update the docs index; update the public API
  baseline.

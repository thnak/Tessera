# Scroll and gestures v1

Status: proposed (Big Step B2, the runtime slice; see [`AGENTS.md`](../../AGENTS.md#big-steps-group-work-dont-micro-step)). Decision:
[ADR-029](../../decisions/ADR-029-interaction-completeness.md) (text editing, scrolling/gestures,
overlays, forms). Companion to
[`input.md`](../design/input.md), [`layout.md`](../design/layout.md),
[`virtualization-v1.md`](virtualization-v1.md), [`mobile-integration.md`](../design/mobile-integration.md),
and [`animation-v1.md`](animation-v1.md) (overscroll/spring-back).

Terms: **V1** is the first release scope ([`AGENTS.md`](../../AGENTS.md#non-negotiables), item 8).
**HAL** is the hardware/OS abstraction layer. **Tick** is one fixed-timestep runtime step.
**Damage** is the screen region that must be repainted. **Fling/coast** is scroll momentum after the
pointer is released. **Overscroll** is a visual stretch past a scroll edge. **Gesture arena** is the per-pointer
claim/reject protocol in section 9.1. **Golden** is a deterministic reference image. **UiId** and
**ItemKey** are the numeric node id ([`automation-ids-v1.md`](automation-ids-v1.md)) and the stable
list-item key ([`virtualization-v1.md`](virtualization-v1.md)). **Reduced motion** is the user/OS
preference described in [`accessibility-v1.md`](accessibility-v1.md). Other terms:
[glossary](../reference/glossary.md). Gap ids (`G-06`, `G-07`) refer to rows in
[`app-completeness-gap-resolutions-v1.md`](../architecture/app-completeness-gap-resolutions-v1.md).

Scrolling and gestures are one system: a drag must decide whether it scrolls, selects, or
activates; nested containers must chain predictably; headless input must be deterministic.

## 1. Scroll container

`Scroll` is a retained node with a scrollable content subtree.

```cpp
struct ScrollState {
    Vec2 offset;              // logical px
    Vec2 velocity;            // px/s, physics
    Extent2D content_size;
    Rect viewport;
    bool clip;
    Axis scroll_axes;         // x/y/both
    ScrollPhysics physics;
    ScrollSnap snap;          // design sketch; the built binding is a side table (section 3.2)
};
```

- Content is laid out at its intrinsic size; the scroll container clips to the viewport.
- Scroll offset is a transform, not a relayout; content marks paint/render dirty only.
- `content_size` comes from layout: for a `Scroll` element (by default a `display: block; overflow: auto` box, user-agent sheet) it is the browser's scrollable overflow, i.e. each child's box plus the container's end padding and border (not for an out-of-flow child), and descendants overflowing their parents up to the first box that clips; a child's end margin is not counted. Changes clamp/retain the offset deterministically.
- Sticky headers/anchors are resolved in the scroll/layout pass; see §6.
- `Scroll` and CSS `overflow: auto|scroll` boxes are the built-in scrollers; custom elements manage their
  own scroll only if declared (see [`custom-elements-v1.md`](custom-elements-v1.md)).

## 2. Scroll state and APIs

```cpp
scroll_to(offset, animated = true);
scroll_by(delta, animated = true);
scroll_into_view(node/ui_id, alignment);
scroll_to_key(item_key, alignment);
stop_scroll();
set_scroll_offset(offset);   // immediate, no animation
```

- Programmatic scroll uses the same clamping/snap/physics as input.
- `scroll_into_view` respects safe area, sticky headers, and virtualized item realization.
- `scroll_to_key` is the supported way to reveal a list/grid item; see
  [`virtualization-v1.md`](virtualization-v1.md).
- Scroll state is snapshot-testable: offset, velocity, viewport, content size, axis, snap.

### 2.1 Implemented core (offset, clipping, wheel, pan, focus, hit-test)

`include/tessera/ui/scene/scroll.hpp` + `src/ui/scene/scroll.cpp` (library `tessera_scene`) implement
the state and operations on `Node`; `src/ui/scene/wheel_dispatch.cpp` owns the wheel default action.

- Model: per-node `scroll_x/scroll_y`, `content_width/height`, `scrollable_x/y`, and optional
  `scrollport_insets` (left/top/right/bottom). The scrollport - the clamp viewport, the paint clip,
  and the hit-test viewport - is the border box inset by those insets; all zero by default (the
  border box), which keeps the pre-inset behaviour byte-identical. Content size is supplied
  explicitly by layout or the caller; layout bounds are never changed by scrolling.
- Clamping: `scroll_to/scroll_by` clamp each scrollable axis to
  `[0, max(0, content - scrollport extent)]`; a non-scrollable axis clamps to 0. `NaN`/infinity
  sanitize to 0. A request that does not change the offset returns `false` and mutates nothing; a
  node with no scrollable axis ignores the request entirely. Changing the offset marks
  `Dirty::Paint | Dirty::Render` (never `Layout`). Viewport/content changes re-clamp the stored
  offset so the invariant always holds. Toggling `scrollable_x/y` also marks
  `Dirty::Paint | Dirty::Render`, even when the clamped offset stays at 0, because the paint clip
  and hit-test clipping of the subtree start or stop with the flag.
- Scrollport insets: negative, `NaN`, and infinite values sanitize to 0 and each axis pair is
  clamped to the box extent (a pair may consume an axis, leaving a zero-extent scrollport and making
  all content scrollable). Setting a different value marks `Dirty::Paint | Dirty::Render`, re-clamps
  the stored offset, and never marks `Layout`. The scene owner (a layout/style pass or the
  application) sets them from the painted border widths; automatic style-to-scene syncing is a later
  slice, so a bordered container must be configured explicitly today.
- Paint: children are offset by `-scroll` because `Node::world_transform()` places them in the
  parent's content space; a scrollable node is a clipping parent (rounded scrollport clip via
  `PaintSink::push_clip`), exactly as documented in
  [`paint-pass.md`](../design/paint-pass.md) section 3.1. The paint pass uses the node's
  `scrollport_insets` when any is non-zero (so the clamp and the clip agree on a bordered
  container), and otherwise derives the padding box from computed style (border box inset by the
  painted border widths); with no border and no insets both paths equal the border box and the
  emitted commands are unchanged. Damage after a scroll is the container's border box, which covers
  the old and new visible content because children are clipped inside it.
- Hit testing: inverse world transforms already account for the scroll offset, and a scroll
  container clips its subtree to the same scrollport box (insets, else the border box), so
  scrolled-out and inset-band points miss. Scroll container clipping applies to hit testing even
  when the node's paint style is not `overflow: hidden`; CSS `overflow` clipping for hit testing
  remains style-free in the scene (deferred). A `pointer-events: none` node is skipped as a target
  while its subtree is still searched, so a gesture goes to whatever is behind it
  ([`stylesheet-v1.md`](stylesheet-v1.md) section 11, `style::sync_interaction_style`). A scroll
  container without explicit insets still hit-clips at its border box while the paint pass clips its
  style padding box: that remaining border-width difference is the documented reason to set the
  insets.
- Wheel: the event dispatches through the normal capture/target/bubble path, then (unless a handler
  set `prevent_default`) the nearest scrollable ancestor, including the target, scrolls by the
  deltas. Wheel deltas are platform wheel units (Win32: one unit per 120-unit notch) converted with
  `kPixelsPerWheelUnit = 100` logical, CSS-like pixels per unit; the sign follows the web (positive
  `dy` scrolls content down). A wheel over a non-scrollable chain dispatches exactly as before and
  changes nothing. Nested containers: the innermost scrollable ancestor consumes the wheel first and
  the remainder chains to the next scrollable ancestor while that container's `allow_chain` holds;
  `overscroll-behavior: contain | none` drops the remainder at that edge (implemented, section 4).
  Each container that moves emits its own `Scroll` event.
- Scroll style inputs (issue #248, [stylesheet-v1.md](stylesheet-v1.md) section 11): the scene node
  stores `scroll-behavior`, `overscroll-behavior` and `overscroll-effect` as resolved enums; the
  style pass fills them with `style::sync_scroll_style` and `scrollbar-gutter` never reaches the
  scene because layout reads it directly.
- Smooth programmatic scroll: `scroll_to_programmatic`/`scroll_by_programmatic` jump when
  `scroll-behavior` is `auto` and otherwise store a clamped target that `advance_scroll_animation`
  moves by a fixed-step exponential approach (time constant 0.1 s, settle epsilon 0.5 px, one `Scroll`
  event per applied step; already settled before the request moves nothing). Retargeting keeps
  continuity (no jump), and reduced motion clamps every smooth request to a jump.
- Overscroll policy: `allow_chain(node)` is derived from `overscroll-behavior` (`auto` only) and
  `animates_overscroll(node)` additionally requires a non-`none` `overscroll-effect` and a resolved
  platform profile that is not `none`; the stretch/bounce visual state itself remains the
  animation-v1 section 7 slice. `contain`/`none` never animate past the edge.
- Scene event: every applied move emits exactly one `EventType::Scroll` to the container (wheel
  default action, `scroll_to`/`scroll_by`, gesture pan, and `scroll_into_view` when it moves a
  container), dispatched through the normal capture/target/bubble path with the container as the
  target. `Event::scroll_x`/`scroll_y` carry the delta the container applied (web sign) and
  `ScrollEventInfo` the resulting `offset_x`/`offset_y` plus the scrollport viewport and content
  extents. A clamped-to-zero, non-scrollable, or unchanged request emits nothing; `prevent_default`
  is advisory and cannot undo an already-applied move, and a handler that scrolls the same container
  again applies that move without emitting a second event (bounded re-entrancy guard). The platform
  never produces `Scroll`; it is synthesized by the scene.
- Gesture pan: with the `InputPump` gesture pipeline enabled, a `Drag` claim whose PointerDown target
  has a scrollable ancestor pans the innermost container with the per-move pointer delta (logical
  pixels, clamped every move). See section 5.2 for the handoff rules, the edge behaviour, and the
  wheel/pan/nested priority.
- `scroll_into_view(node)`: adjusts each scrollable ancestor (inner to outer) until the node's world
  rect is inside that ancestor's scrollport. Already-visible axes are untouched and an oversized
  node aligns to its start edge, so the call is idempotent. `FocusManager::request_focus` calls it
  after a successful focus change, so Tab/Shift+Tab traversal and programmatic `request_focus`
  scroll the target into view; an already-visible node does not move. A pointer press is the
  exception: as in a browser, it scrolls nothing (`request_focus(node, false)`).

Deferred: inertia/spring-back/overscroll physics and the stretch/bounce paint state, fling after a
pan release, snap, virtualization, automatic style-to-scene scrollport insets
(callers set them today), scroll-linked animation, and layout-produced content sizes for anything but the
`Scroll` element (`apply_layout` sets its content size to the extent of its children; ADR-087). Nested
chaining and the scroll style properties are implemented (section 4 and the bullets above), and so are
notched-wheel smoothing and the overlay scrollbar (thumb paint, hover pin, thumb drag, track paging;
[`interaction-defaults-v1.md`](interaction-defaults-v1.md) sections 7.2 and 7.4, #1274); keyboard scrolling
(#1402), fling, the stretch and the trackpad release (#1403), the thumb's hold as a timer wake (#1404) and
`scrollbar-width` / `scrollbar-color` (#1405) are implemented too.

## 3. Physics

| Input | Behavior |
|---|---|
| Wheel (notch) | discrete steps, smoothed with a bounded exponential approach, coalesced by tick; [`interaction-defaults-v1.md`](interaction-defaults-v1.md) section 7.2 |
| Trackpad (continuous wheel) | pixel deltas applied 1:1, OS inertia accepted, stretch at the edge (section 7.1 there) |
| Touch/pen drag | 1:1 after the drag threshold until release, then a fling (section 7.3 there); a quick flick that the arena claims as a swipe pans and flings the same way |
| Keyboard | line/page/home/end; focus-aware |
| Gamepad | not specified for V1 (no decision yet); normalized axis with deadzone |
| Scrollbar | thumb drag, track click, min thumb size |
| Programmatic | animated or immediate; cancellable |

- Fling uses a bounded decay curve (`v *= 0.998 ^ dt_ms`, clamp 8000 px/s, [`interaction-defaults-v1.md`](interaction-defaults-v1.md) section 7.3); no unbounded animation.
- Rubber-band/overscroll is opt-in per axis/container; it never changes content size.
- Paging/snap uses a deterministic target selection; reduced motion makes it immediate.
- Scroll physics are platform-profiled but the state machine is shared. The decay, clamp,
  minimum speed, edge share and overscroll limit/stiffness are data in a `ScrollPhysicsProfile`
  (`scroll_physics.hpp`, implemented issue #1861 slice 3); the neutral `Default` profile holds the
  values quoted above and every headless router starts on it. An app may override the profile
  through `HostConfig`/`WindowOptions`, otherwise the running platform selects it.
- Windows keeps the current default physics until they are measured on touch hardware (owner, 2026-12-23, #1861).
- Under reduced motion edge bounce is off and a fling coasts on the profile's stronger
  `reduced_motion_fling_decay_per_ms` (shortened, not dropped); the step is still the injected
  `dt`, so profiles stay deterministic under `ManualClock`.
- No busy-wait; scroll animation is driven by the frame loop and stops at rest.

### 3.1 Overscroll animation (stretch/spring-back)

Normative effect behavior: [`animation-v1.md`](animation-v1.md) §7. Overscroll is a visual state,
not a scroll offset:

```cpp
struct OverscrollState {
    Vec2 visual;        // stretched/translated px, 0 at rest
    Vec2 velocity;
    bool active;
    OverscrollEffect effect;   // None/Glow/Stretch/Bounce/Platform
};
```

- `ScrollState.offset` stays clamped; `visual` is applied as a content-layer transform.
- Drag beyond an edge uses asymptotic resistance:
  `visual = max * raw / (raw + max)`, with `max = min(viewport*ratio, px_cap)`.
- Release runs a damped spring (`-k*visual - c*velocity`) back to zero at fixed dt; stop at
  `|visual| < 0.5 px && |velocity| < 5 px/s`.
- A new pointer down catches the current visual value and cancels the spring without a jump.
- Stretch/bounce applies to content only; sticky headers, scrollbars, and overlays do not
  stretch. No relayout; damage is the old/new visual union.
- Nested scroll: only the last eligible container applies the effect; chaining remains governed
  by `overscroll-behavior`. `contain`/`none` do not animate past the edge. The requesting property is
  `overscroll-effect` (implemented in the registry and on the scene node as the resolved effect;
  `platform` asks the HAL profile to pick one, `none` disables it).
- Content fitting the viewport, wrong axis, or reduced motion -> no overscroll.
- Platform profile: `Platform` resolves via HAL (iOS/macOS stretch; Android stretch/legacy glow;
  Windows/Linux none for wheel, stretch for touch where supported). Apps may override. This is the
  opt-in `platform` profile only; the default is one Tessera profile by input kind.
- The effect never changes content size, focus, selection, or automation IDs.

### 3.2 Scroll snap (implemented)

`scroll-snap-type` and `scroll-snap-align` with `scroll-padding-*` and `scroll-margin-*` (issue #1308)
bind to the controller through `scroll_snap.hpp`. The style sync records a snap container (axis,
`mandatory` or `proximity`, padding) and each snap area (block and inline alignment, margin) in a
thread-local side table keyed by node, so a plain node pays no byte and the node ledger does not
move; the Node destructor drops a node's records through the scroll registry. The paint style sync
re-asserts the records on every memo hit (they live outside the memo's proof), so a restyle, a
hidden pass, or a memo eviction can never leave a stale or missing role behind.

- **Target:** a container at rest at offset `(x, y)` settles, per snapping axis, on the nearest snap
  position among its areas (descendants with a `scroll-snap-align`, not looking inside a nested scroll
  container, which owns its own). An area aligns its `start`, `center` or `end` edge (border box
  outset by `scroll-margin`) with the same edge of the snapport (the scrollport inset by
  `scroll-padding`); the position is clamped to the scroll range and a tie goes to the lower one.
  `mandatory` always snaps; `proximity` only when the nearest position is within a quarter of the
  scrollport, which is the distance CSS leaves to the user agent.
- **When:** a pan released without a fling (a slow or stale release) and a fling that comes to rest
  start the eased move to the nearest target (`scroll_snap::settle`, the smooth-scroll animation);
  reduced motion makes it a jump. A drag released past an edge springs back as before.
- **Wheel and keyboard (directional):** a notch wheel step (and an arrow / Page Up / Page Down
  through the same smooth path, or their immediate path when wheel smoothing is off) records the
  direction and size of the applied step; when the move comes to rest the controller settles
  directionally (`scroll_snap::settle_directional`) instead of to the nearest position:
  - offset not on a snap position -> the nearest snap position in the direction of the last step
    (so a forward notch never retreats to a closer position behind it);
  - offset exactly on a snap position -> stay there unless the gesture overshot that position by at
    least half the distance to the following one, then go to the following one.
  Proximity reach applies to both. A direction reversal restarts the gesture at the turning point.
- **Scroll snap stop:** `scroll-snap-stop: always` caps a directional settle at the first such
  position past the gesture origin, so one wheel/key gesture never skips it. The nearest settle
  used by drag release and fling does not consult it yet (a fling is steered by momentum, not by
  the gesture's accumulated delta).
- **Scroll into view:** `scroll_into_view` (focus traversal, the `scrollIntoView` ref action, and
  automation) expands the revealed rect by the target's `scroll-margin-*` and shrinks the effective
  window by the scroller's `scroll-padding-*` inside the alignment math; percentages resolve
  against the scroller's scrollport extent on the axis. Every caller shares the function, so all
  see the same result.
- **Not yet:** a fling is not steered to a snap position while it flies, and `scroll-snap-stop`
  only constrains the directional (wheel/key) settle. Scroll-driven animations: see
  [`animation-runtime/`](../design/animation-runtime/interpolation-composition-scroll.md) section 18.

Tests: `tests/unit/scroll_snap_tests.cpp` (target selection, directional settle, margins in
scroll-into-view) and `tests/unit/key_scroll_tests.cpp` (the keyboard steps that feed it).

## 4. Nested scroll

- A pointer/wheel event targets the deepest scrollable under the point.
- Scroll chaining: the inner container consumes until its limit, then the remainder moves to the
  nearest outer scroll container if `overscroll-behavior` allows it (it sets the `allow_chain` field;
  there is no CSS `scroll-chain` property). This is implemented for wheel deltas, pointer-pan deltas
  and fling momentum: the loop is bounded by tree depth, one `Scroll` event per container that moved,
  and `contain`/`none` stop the remainder at that edge. A fling reaching an edge hands its remaining
  delta and velocity to the next scroll ancestor while `auto` chains; only the last eligible
  container keeps the stretch/spring edge hand-off.
- Capture/target/bubble still applies to input events; `prevent_default` stops default scroll.
- A gesture arena decides between scroll, drag, selection, and custom element capture.
- Nested scroll must not cause layout thrash or double-apply deltas.
- `scroll-behavior: auto|smooth` and `overscroll-behavior: auto|contain|none` are style/runtime
  inputs, not component logic (stylesheet side: [`stylesheet-v1.md`](stylesheet-v1.md) section 11);
  `overscroll-effect` names the visual effect the container requests (animation-v1 section 7).

## 5. Gesture recognition

Recognizers: tap, double-tap, long-press, drag/pan, swipe, pinch, rotate, wheel, edge-swipe.

```cpp
struct GestureConfig {
    float tap_slop;
    float long_press_ms;
    float drag_threshold;
    bool simultaneous;
};
```

Rules:

- Recognizers live in the input/runtime layer; components opt in with handlers.
- Arena: recognizers claim/reject; a scroll container claims pan after slop; a child drag can
  win with capture.
- Pointer capture routes move/up/cancel to the winner; cancel is first-class.
- Multi-touch: per-pointer ids; pinch/rotate use two pointers; no global pointer state.
- Mouse/pen/touch share the normalized pointer model; pressure/tilt/orientation preserved.
- Custom elements may consume raw pointer events or use recognizers; see [`custom-elements-v1.md`](custom-elements-v1.md) section 8.
- Gesture handlers run on the UI thread, at tick boundaries; no layout/render/block.
- Reduced motion/disability alternatives: keyboard/accessibility actions for scroll/drag.

### 5.1 Implemented arena slice

`include/tessera/ui/gesture.hpp` + `src/ui/input/gesture_*.cpp` implement the recognition model and
arena as a pure, scene-independent state machine (no scroll integration, no platform translation):

- Model: `GestureKind { Tap, DoubleTap, LongPress, Drag, Swipe, Pinch, Rotate }`,
  `GesturePhase { Began, Changed, Ended, Canceled }`, `GestureEvent`, and `GestureConfig`.
- `GestureArena` consumes normalized `InputEvent`s plus `tick(timestamp_s)` for time-driven
  recognizers. It keeps up to 8 recognizers and 4 per-pointer slots in fixed arrays, emits through
  a bounded 32-event sink, and never allocates, reads the wall clock, or uses RTTI. Per-pointer
  state is keyed by `pointer_id` only; a second pointer joins while `simultaneous` is true
  (otherwise a pointer down during an active press is ignored).
- Protocol: recognizers are polled in registration order and return Ignore/Claim/Reject. The first
  claim wins its pointer; a two-pointer recognizer wins every active pointer. Losers receive
  `on_claim_lost(pointer_id)` to drop per-pointer state without emitting events, and only the
  winner receives subsequent move/up. `PointerCancel` is first-class: a winner that emitted `Began`
  emits `Canceled`; a press canceled before any gesture began emits no gesture event. Window
  `Focus`/`Blur` input cancels every active pointer.
- Built-in recognizers: `TapRecognizer` (tap slop, double-tap window), `LongPressRecognizer`
  (timestamp-driven via tick or observed elapsed time), `DragRecognizer` (threshold, `Began` only
  once), `SwipeRecognizer` (distance plus a deterministic event-time velocity window, direction is
  the sign of the final `dx`/`dy`), and `PinchRotateRecognizer` (two pointer ids, scale/rotation,
  emits Pinch and Rotate event streams).
- Defaults: `tap_slop = 8` logical px, `long_press_ms = 500`, `drag_threshold = 8` logical px,
  `double_tap_ms = 300`, `simultaneous = true`. Gesture `dx`/`dy` are the total displacement from
  the press point.
- Determinism: the same event script produces an identical `GestureEvent` log
  (`tests/unit/gesture_arena_tests.cpp`, `tests/unit/gesture_recognizer_tests.cpp`).

Pipeline integration (implemented in `InputPump`; additive, v1 has no gesture claims that suppress
pointer events):

- Opt-in: `InputPump::enable_gestures(config)` owns one `GestureArena` and registers the built-in
  recognizers in the v1 priority order `LongPress, Tap/DoubleTap, PinchRotate, Swipe, Drag` (a
  two-pointer recognizer handles a lone pointer as Ignore; a fast swipe beats a plain drag). A
  second call only updates the config.
- Feed order: the pump feeds the arena exactly once per dispatched `InputEvent`, in queue order,
  immediately after the router ran for that event. The sampler's adjacent-move coalescing happens
  before feeding, so the arena sees the same coalesced moves the router sees. Pointer dispatch,
  capture, and focus are byte-identical with or without a gesture sink installed; gestures are
  recorded, never consumed, in v1 (scroll claiming is a later slice).
- Target: `GestureEvent::target_id` is the opaque `NodeId` of the deepest hit node under the
  pointer at `PointerDown` (0 = none, never a raw pointer). The arena stores it in the pointer slot
  and stamps it on every gesture event for that pointer, including `Canceled`. Two-pointer
  gestures report the first pointer's target. Later hits, relayouts, and node removal do not
  rewrite it; a removed node keeps reporting the stored id and the consumer decides how to resolve
  it.
- Time: `InputPump::tick(timestamp_s)` is called from the application/frame path once per tick with
  the sampled loop time; it drives time-based recognizers such as long press and never reads the
  wall clock.
- Delivery: the caller installs `InputPump::GestureCallback` (a plain function pointer plus opaque
  user data; no `std::function` allocation). It is invoked synchronously on the pumping thread for
  every event produced by a `pump`/`tick` call, in emission order. The arena's fixed 32-event sink
  bounds one call; extra events beyond that bound are dropped and no per-event allocation occurs.
- Ordering: events are delivered in the order they were emitted; one pointer's sequence is never
  reordered relative to another's, and two-pointer events carry both ids
  (`pointer_id`, `secondary_pointer_id`). `Focus`/`Blur` input cancels every active gesture pointer,
  and `InputPump::reset()` drops gesture state without emitting events.
- Determinism: the same queued event script produces an identical gesture log through the pump and
  when the same events plus target ids are fed to a bare arena
  (`tests/unit/gesture_pipeline_tests.cpp`).

Still open: target re-resolution on hover/move, per-pointer recognizers (`gesture_arena()`),
device-pixel slop, velocity/tilt/orientation, wheel/edge-swipe, OS edge gestures, accessibility.

### 5.2 Gesture pan to scroll (implemented)

`InputPump` (library `tessera_input_pump`) hands the built-in `Drag` claim to the scroll model; this
is the first slice where a gesture changes scene state.

- Trigger: a touch or pen `Drag` `Began` (never a mouse) whose pointer-down target resolves to a
  scroll container (the innermost scrollable ancestor, the target included). `GestureEvent::target_id` is resolved against the pump
  root on every event via `scroll_target_for_id`, so a removed subtree stops the pan instead of
  leaving a dangling pointer. A press over a non-scrollable chain produces no scroll; the Drag events
  still reach the gesture callback and pointer events still dispatch (the arena has no scene
  knowledge, so a per-target claim filter is deferred; the scroll handoff only declines to act).
- Motion: `GestureEvent::dx/dy` are cumulative from the press point, so the handoff scrolls by the
  increment since the previous event. Content follows the pointer: a downward drag decreases
  `scroll_y`, a rightward drag decreases `scroll_x`. The displacement used to cross the drag
  threshold is consumed by the claim and not applied (no jump on claim).
- Clamp and edges: `scroll_by` clamps every move. At an edge the drag keeps its claim and the
  remainder chains to the next scroll ancestor per section 4 (`contain`/`none` drop it); a release
  starts a fling, and an edge hands the remaining velocity onward.
- End/cancel: `Ended` applies the remaining tail delta (the pointer can move between the last move
  event and the release) and releases the pointer slot; `Canceled` (pointer cancel or window
  blur/focus) stops immediately and drops the remaining delta. `InputPump::reset()` clears pan slots
  without emitting gesture events.
- Priority: wheel routing is unchanged (a wheel over a scrollable node scrolls the innermost
  ancestor; `prevent_default` still suppresses it). Wheel and pan are independent input paths. For
  both, nested containers resolve to the innermost scrollable ancestor of the event/down target and
  chain outward per section 4. Gesture pan needs `enable_gestures()`; pointer dispatch and focus are
  unchanged whether or not the pan scrolls.
- Determinism: the handoff reads only the arena's event stream and scene state (no wall clock, no
  allocation; at most `GestureArena::kMaxPointers` pan slots), so the same event script produces the
  same offsets (`tests/unit/scroll_pan_tests.cpp`).

### 5.3 Gesture props and scene dispatch (implemented, issue #1861)

`View`, `Text`, `Button` and `Scroll` accept `onTap`, `onDoubleTap`, `onDrag`, `onSwipe`, `onPinch`
and `onRotate` (payload `GestureEvent`: `phase`, node-local `x`/`y`, `velocityX`/`velocityY`,
`scale`, `rotation`, `pointerKind`) plus the capture forms `onTapCapture`, `onDoubleTapCapture`,
`onDragCapture`, `onSwipeCapture`, `onPinchCapture`, `onRotateCapture` and `onLongPressCapture`.
`onLongPress` keeps its single-shot `LongPressEvent` payload. No hook form exists.

- Routing: `InputPump` events reach the scene only when the PointerDown target chain carries a
  binding for that gesture EventType (same rule as `onLongPress`), so a binding-less scene keeps the
  old route log. The scene Event borrows the arena `GestureEvent` (same slot as the borrowed text
  view) and converts it through `gesture_event_info`; x/y are mapped into each binding node's box
  space like a pointer event.
- Priority and conflicts: dispatch is capture -> target -> bubble. The innermost target runs before
  its ancestors in the bubble phase; an ancestor `on<Gesture>Capture` handler runs first and claims
  the gesture with `e.stopPropagation()` (target and bubble handlers do not see it). `touch-action`
  still decides which pan directions belong to scrolling and gates pinch/rotate delivery
  (`pinch-zoom`). A handler's `e.preventDefault()` suppresses the default scroll pan for that
  event (and stops an active pan when it arrives mid-drag); without it the drag/swipe still pans.
- Phases and payload: Tap/DoubleTap fire once with phase `ended`; Drag/Swipe/Pinch/Rotate emit
  `began`, `changed`, `ended`, and `canceled` on `PointerCancel`/window blur. Drag/Swipe report the
  pointer velocity in logical px/s, Pinch/Rotate report the two-pointer midpoint velocity, `scale`
  (distance / start distance) and `rotation` in radians, and every event carries the device
  `pointerKind`. A canceled press before any gesture begins emits nothing.
- Determinism: multi-touch streams with `ManualClock` produce identical payload and propagation
  logs (`tests/unit/gesture_scene_tests.cpp`; compiler side `tests/unit/lowering_gesture_events_tests.cpp`
  and `tests/unit/codegen_gesture_props_tests.cpp`).

### 5.4 Scroll pinch and double-tap zoom (implemented, issue #1861)

`Scroll` accepts `zoomable`, `minZoom` (default 1) and `maxZoom` (default 4); a zoomable container
scrolls and zooms both axes with offsets clamped to the scaled extent. `Pinch` scales by
`start_zoom * event.scale` and anchors the midpoint (`offset = (focus + offset) / zoom * next - focus`,
then clamps); the claim consumes the threshold movement, a limit changes nothing, and `Canceled`
keeps the reached scale. A touch/pen double tap toggles the neutral scale and the 2x step (both
clamped; v1 has no step prop) with the same anchoring, as a fixed 220 ms ease-out animation stepped
by the frame loop's `dt`; the start stores the content point under the tap, so the last step equals
one `scroll_zoom_about` and repeated clamping cannot drift it. Reduced motion applies it immediately.
The zoom cancels a fling on the ancestor chain and a pending smooth move, and is a no-op when not
zoomable or already at the target. A scene `onPinch`/`onDoubleTap` `preventDefault` and
`touch-action` without `pinch-zoom` suppress the default; a mouse double-click stays selection/edit
behavior; custom elements get raw pinch/rotate ([section 8](custom-elements-v1.md)). Determinism: `tests/unit/scroll_zoom_tests.cpp`.

## 6. Sticky, anchoring, and focus

- `position: sticky` (`scene/sticky.hpp`): laid out in flow, then kept by its insets in each axis's
  nearest scrollport, inside its parent, with no relayout; margins, `scroll-padding`, `calc()` not counted.
- Scroll anchoring (CSS Scroll Anchoring 1, `overflow-anchor`; #1861) runs in the layout apply: the
  anchor is the first node wholly inside the scrollport (looking inside a partly visible one), and
  the offset moves so it keeps its visual place, zoom included. `none` on the container or on a
  subtree opts it out, the top of the range is never anchored, and a chat keeps its end in view by
  opting the messages out and leaving a 1 px sentinel after them. Virtual collections anchor by item
  key ([`virtualization-v1.md`](virtualization-v1.md) section 6); `scroll_anchor_tests`.
- Focused/selected item is kept visible on layout/content changes when the item still exists
  after the change. Implemented for focus changes: `FocusManager::request_focus` reveals the target
  in its scrollable ancestors (see section 2.1).
- Virtualized lists realize the focused item first ([`virtualization-v1.md`](virtualization-v1.md) section 7).
- Scrollbars are painted overlays; they do not affect layout unless `scrollbar-gutter` is set.
  `scrollbar-gutter: stable` reserves the overlay width inside the scrollport in layout (implemented
  as inline-end content insets, 8 px, mirrored in RTL), so content and children never slide under the
  overlay; `auto` keeps the overlay out of layout. With `box-sizing: border-box` the authored inline
  size is preserved and the content box narrows; under `content-box` the added gutter grows the box
  by 8 px (an old-engine limitation of reserving space inside a content-box width).

## 7. Rendering and dirty behavior

- Scrolling changes a transform; it does not relayout content.
- Damage is the viewport union of old/new visible content; full redraw only when required.
- Sticky/scrollbar overlays mark their own regions dirty.
- Virtualized containers recycle nodes; scroll offset drives the realized window.
- No per-frame allocation in the steady-state scroll path.

## 8. Accessibility

- Scroll containers expose role, scroll extent, and scroll actions (line/page/start/end).
- Keyboard focus scrolls into view; screen-reader focus does not fight the caret.
- Dragging/gesture-only actions must have keyboard/accessibility equivalents.
- Announce selection changes at a bounded rate; never announce every scroll pixel.

## 9. Determinism and tests

- Fixed clock, DPI, input script; no inertial randomness.
- Implemented coverage: clamping/dirty domains, wheel routing/sign/`prevent_default`, paint
  offset + scrollport clip, hit testing with an offset, damage after a scroll, nested containers,
  scrollport insets (sanitization, clamp/paint/hit-test agreement), gesture-pan scrolling
  (touch/mouse, clamps, cancel, non-scrollable, determinism) and focus scroll-into-view
  (programmatic and Tab/Shift+Tab, already-visible, nested, insets) in `tests/unit/scroll_tests.cpp`
  (`scroll_core`), `tests/unit/scroll_pan_tests.cpp` (`scroll_pan`),
  `tests/unit/scroll_focus_tests.cpp` (`scroll_focus`), `tests/unit/scroll_insets_tests.cpp`
  (`scroll_insets`), and `tests/unit/paint_clip_tests.cpp` (`paint_clip`). The scroll style
  properties (chaining with `contain`/`none`, smooth versus jump, `overscroll-effect` policy,
  `scrollbar-gutter` reservation and the layout signature) are covered by
  `tests/unit/scroll_properties_tests.cpp` (`scroll_properties`). Platform scroll physics profiles
  (selection, app override, per-profile clamp/decay/limit/edge share, and the reduced-motion
  shortening) are covered by `tests/unit/scroll_physics_tests.cpp` (`scroll_physics`).
- Test: wheel/trackpad, drag/fling, nested scroll chaining, snap/paging, rubber band,
  overscroll resistance/release/interrupt/reduced motion, keyboard, scroll-into-view,
  sticky/anchoring, focus/selection, virtualized lists, RTL axes, multi-touch pinch/rotate,
  cancel/capture.
- Snapshot offset/velocity/viewport/content size/overscroll visual; golden stretch/bounce/glow,
  sticky/scrollbar/caret cases.
- Headless gestures use the same recognizer/scroll path; no wall clock.

## 9.1 Detail design

Ownership:

| Component | Owns | Does not own |
|---|---|---|
| `ScrollNode` | offset, viewport/content size, axes, physics/snap config | Content layout, item realization |
| `ScrollController` | clamp/animate/scroll-to/into-view, anchoring | Gesture recognition |
| `GestureArena` (input) | per-pointer recognizer claims, capture, cancellation | Scroll offset policy |
| `VirtualList/Grid` | realized range, item measurement/keys | Offset/physics |
| `Platform/HAL` | OS edge/back gesture policy, wheel/touch normalization | App scroll semantics |

Gesture arena protocol:

```text
PointerDown: create arena for pointer; register recognizers (tap/drag/scroll/custom)
PointerMove: each recognizer updates; claim(winner) or reject(); arena cancels others
PointerUp: winner finalizes; losers cancel; capture releases
PointerCancel/window blur: cancel all; no callbacks after teardown
```

Precedence:

1. System/OS gestures (back/home/edge) are declared by HAL policy; app cannot swallow them.
2. A focused text selection drag can claim before scroll after its slop is exceeded. `user-select`
   gates whether that selection gesture may start: `none` on the target or inherited from an
   ancestor blocks it, `text` allows it, and an editable `TextInput`/`TextArea` always allows it
   ([`stylesheet-v1.md`](stylesheet-v1.md) section 11).
3. A custom element may claim its declared gesture; otherwise the nearest scrollable claims pan.
4. A long-press menu vs drag is decided by the arena, not by both handlers firing.

Scroll state machine:

```text
Idle -> Dragging -> Coasting -> Snapping -> Idle
  \-> Overscrolling -> SpringBack -> Idle
  \-> Cancelled (pointer cancel/background/layout reset)
```

- `Dragging`: offset follows pointer 1:1 after slop; at an edge, beyond-edge delta feeds
  `OverscrollState.visual` with resistance; offset remains clamped.
- `Coasting`: velocity decays to zero; a new touch cancels within a frame.
- `Snapping`: choose a deterministic target from position/velocity; reduce motion = immediate.
- `Overscrolling`: pointer is beyond the edge; no fling; visual follows resistance.
- `SpringBack`: damped spring from the release visual/velocity to zero; interruptible.
- Every transition clamps offset to `[min,max]`; content size changes re-clamp and may cancel.

Nested scroll algorithm:

```text
delta = input_delta
for node in target_to_root:
    consumed = node.consume(delta)
    delta -= consumed
    if delta == 0 or !node.allow_chain: break
apply overscroll only to the last eligible node
```

- A child at its limit chains only if `overscroll-behavior` allows; `allow_chain` is the internal
  field derived from it, not a CSS property.
- Wheel deltas coalesce by tick; touch deltas are not coalesced across down/up.
- Do not re-enter layout during dispatch; content size updates arrive at the next tick.

Sticky/anchoring:

- Sticky offsets are resolved after scroll offset and before paint; pinned nodes are constrained
  to their scroll container.
- Scroll anchoring records the first visible stable key and its offset delta; apply the delta
  after content changes above it, unless a programmatic scroll is active.
- Virtualized lists anchor by `(UiId, ItemKey)` and realize the anchor before measuring.

Failure/edge cases:

- RTL maps logical start/end to physical axes without changing content order.
- Content shrink clamps offset; content grow does not jump unless anchoring says so.
- Hidden/occluded stops animation; resume re-clamps.
- Custom element internal scroll must be declared and must not fight the parent arena.
- Pointer cancel/background cancels drag/coast and releases capture.

Gap-closure decisions:

- **G-06**: recognizers/arena live in `ui/input`; a recognizer claims/rejects per pointer and
  the winner owns capture. HAL reserves system back/home/edge gestures; an app may opt into an
  edge gesture only on platforms that allow it (which platforms is not specified). Custom elements consume only declared
  gestures (`capture_pointer` + claim), and internal scroll must be declared.
- **G-07**: overlay scrollbars by default (8 px visual, 24 px hit target); sticky nodes clamp
  within their scroll container; RTL uses logical axes and non-negative start offsets.

## 10. Deferred/open questions

Gesture props, momentum handoff, physics profiles, anchoring and Scroll pinch/double-tap zoom
(sections 5.3, 5.4, 4, 3 and 6) and custom-element pinch/rotate are implemented (issue #1861; see
[`samples/photo-viewer`](../../samples/photo-viewer/README.md)). The items below stay open.

- Scrollbar timing and overlay-vs-gutter are decided once for every platform (hold 800 ms, fade 150 ms, overlay; [`interaction-defaults-v1.md`](interaction-defaults-v1.md) section 7.4); the thumb, its hold timer and its style properties are implemented (#1274, #1404, #1405).
- Pull-to-refresh/custom overscroll effects (library, not core).
- Scroll anchoring heuristics tuned for virtualized lists (they anchor by key, section 6 there).

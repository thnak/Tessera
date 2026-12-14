# Animation runtime

Status: implemented B2 runtime slice. Normative behavior lives in
[`animation-v1.md`](../specs/animation-v1.md); this document explains how the C++ runtime is
assembled, how the pieces interact, and which ordering guarantees callers can rely on.

## 1. Scope

The runtime covers declarative animation that is sampled by the fixed-step loop:

- CSS transitions and `@keyframes` animations, parsed by the style/animation modules.
- Numeric transitions and animated values that use the same `AnimationRuntime`.
- Springs through `SpringRuntime`.
- Per-target style overlays and dirty-domain reporting.
- Wake integration with `RuntimeLoop`.
- Reduced-motion policy.

It does not read wall-clock time. Every advance is an explicit `tick(dt)` with a finite,
non-negative `dt`.

## 2. Module map

| File | Responsibility |
|---|---|
| `ui/animation/keyframes.hpp` | Sample a `KeyframeBlock` at a given elapsed time, including direction, iterations, delay, and fill. |
| `ui/animation/easing.hpp` | Linear, preset, cubic-bezier, and steps evaluation. |
| `ui/animation/runtime.hpp` | Active entries, retained fills, pause/resume/stop/restart, completion callbacks, samples, wake state, dirty domains, reduced-motion timing. |
| `ui/animation/scroll_timeline.hpp` | Scene-free scroll source: axis metrics in, clamped progress and a change epoch out (section 18). |
| `ui/animation/animation_start.hpp` | Resolve keyframes by name and start parsed `AnimationSpec` values. |
| `ui/animation/animation_style.hpp` | Parse computed style, start/ensure/sync style animations, apply play state. |
| `ui/animation/transition_runtime.hpp` | Start matched transitions, diff computed styles, supersede target/property entries. |
| `ui/animation/spring.hpp` | Deterministic semi-implicit Euler spring with retarget and epsilon settle. |
| `ui/animation/spring_runtime.hpp` | Turn spring state into property samples; snap under reduced motion. |
| `ui/animation/style_overlay.hpp` | Apply samples and tick results onto per-target `ComputedStyle`. |
| `ui/animation/property_dirty.hpp` | Map declarations to style/layout/paint/render dirty domains. |
| `ui/animation/loop_bridge.hpp` | Tick the runtime and request `RuntimeLoop` frames only when work remains. |
| `src/ui/animation/runtime_scroll.cpp` | The scroll-timeline mapping: progress to elapsed, per tick (section 18). |

## 3. Data model

```cpp
struct AnimationInput {
    std::uint64_t target;
    style::KeyframeBlock keyframes;
    KeyframeTiming timing;
    AnimationCallback on_complete;
    std::string property;
    bool paused;
};

struct AnimationEntry {
    AnimationId id;
    std::uint64_t target;
    style::KeyframeBlock keyframes;
    KeyframeTiming timing;
    double elapsed;
    AnimationCallback on_complete;
    std::string property;
    bool paused;
};
```

An entry lives in exactly one of two collections:

- `entries_` — active animations. Paused entries are still active.
- `fills_` — retained `forwards`/`both` final samples after completion.

`active()` counts `entries_`; `settled()` counts `fills_`; `empty()` means no active entries.
A runtime can therefore be "empty" while still holding settled style state.

Ids start at `1` and are never reused. `0` is always invalid.

## 4. Starting an animation

`AnimationRuntime::start(AnimationInput)`:

1. Applies reduced-motion timing if enabled.
2. Allocates a fresh id.
3. Removes an existing retained fill for the same target when either the new keyframes name
   matches or the new non-empty property matches.
4. Appends the new active entry.

Starting the same target/name replaces the old fill instead of stacking two final states.
Starting a different name or property leaves unrelated fills intact.

`start_animations`/`start_style_animations` resolve keyframes first. `none`, empty names, missing
blocks, and non-positive iteration counts produce no entry.

## 5. Tick ordering

`AnimationRuntime::tick(dt)` has a deliberate order:

1. Reject non-finite or negative `dt`. The runtime reports `keep_awake` if any unpaused entry
   exists and changes no state.
2. Advance every unpaused entry by `dt`.
3. Move entries that reached their end into the finished set.
4. For `forwards`/`both`, clamp the elapsed time to the final sample and retain the entry in
   `fills_`.
5. Remove finished entries from the active list.
6. Invoke completion callbacks in finished-entry order, with the original ids.
7. Sample every entry still active, then every retained fill.
8. Accumulate dirty domains from those samples.
9. Set `keep_awake` from the post-callback active entries.

The post-callback phase is important. A callback may clear, stop, restart, or start animations,
and the tick result must describe the runtime after those changes:

- `clear()` in a callback produces no samples and no dirty domains.
- Stopping a sibling drops that sibling's sample.
- Restarting a finished fill produces a zero-time sample, not the old final sample.
- Starting a new animation produces its zero-time sample.

Callbacks never run for entries removed by `stop`/`clear` without finishing.

## 6. Pausing and resuming

- `pause(id)` holds the entry where it is; `resume(id)` continues from that elapsed time.
- Target and target/name variants apply the same operation to matching active entries and return
  the number of matches, including already-paused or already-running entries.
- Empty or case-mismatched names match nothing.
- Retained fills are ignored by pause/resume.
- Paused entries still emit their held sample on each tick for stable overlay rendering, but do not
  advance, finish, fire callbacks, or keep the loop awake.
- A runtime with only paused entries sleeps.

## 7. Retained fills

`forwards` and `both` fills are replayed every tick:

- They contribute samples and dirty domains.
- They do not wake the loop and do not repeat completion callbacks.
- `target_name_state(target, name)` counts them in `settled`, not `active`.
- Starting a replacement for the same target/name or target/property removes the old fill.
- `stop`, `stop_target`, `stop_target_name`, `stop_target_property`, and `clear` remove fills.
- `restart_target_name` and `restart(id)` revive a fill from time zero, preserving its id,
  property, and callback.

## 8. Stopping and restarting

| Operation | Active entries | Retained fills | Callbacks |
|---|---|---|---|
| `stop(id)` | Removes the id | Removes the id | Not fired |
| `stop_target(target)` | Removes all for target | Removes all for target | Not fired |
| `stop_target_name(target, name)` | Exact target/name | Exact target/name | Not fired |
| `stop_target_property(target, property)` | Exact target/property | Exact target/property | Not fired |
| `clear()` | All | All | Not fired |
| `restart_target_name(target, name)` | Reset and unpause | Revive at zero | Later finish fires again |
| `restart(id)` | Reset and unpause | Revive at zero | Later finish fires again |

Name matching is exact and case-sensitive. Unknown targets, names, properties, ids, and `id == 0`
leave state unchanged.

## 9. Style reconciliation

`parse_style_animations` reads longhands first and falls back to the `animation` shorthand. It keeps
longhand values authoritative when both forms are present.

`start_style_animations` starts parsed specs. `apply_style_play_state` changes only matching
active names and returns the number changed. `ensure_style_animations` is idempotent:

- Reuse an existing active target/name entry and apply play state.
- Skip a name that exists only as a retained fill.
- Start only missing names.
- Return ids in spec order.

`sync_style_animations` adds removal:

- Parse the computed style.
- Stop active and retained-fill names for the target that are absent from the desired list.
- Ensure the desired names.
- Return `ok`, `started`, `stopped`, and active ids.

`animation-name: none` means an empty desired list and stops every named entry for that target.
Parse errors return `ok == false` and mutate nothing. Entries with empty keyframe names belong to
property-only transitions and are not removed by name sync. Other targets are untouched.

### The frame-pipeline bridge (issue #271)

Neither half of the reconciliation had a production caller: `start_style_transitions` and
`sync_style_animations` were driven by tests only, so a stylesheet could declare
`transition: opacity 200ms linear` or `animation: fade 1s` and nothing ran. `StyleBridge`
(`animation/style_bridge.hpp`) is that caller, and `FramePipeline::sync_style` runs it as part of the
style stage.

`parse_style_transitions(computed_style)` is the transition counterpart of
`parse_style_animations`: it reads `transition-property`/`-duration`/`-delay`/`-timing-function`
when `transition-property` is present and otherwise falls back to the `transition` shorthand, reusing
`parse_transition_longhands`/`parse_transition_list` so there is one grammar. An undeclared
transition parses to an empty, valid list (both property sets have an empty registry initial value),
not to `all 0s`.

**Which change class starts a transition.** Any computed-style change between two style stages. The
bridge runs inside `sync_style`, which the host enters for every style-affecting change — class, id,
attribute, inline style, pseudo-state, an inherited value, a media/container query, or a theme — so
all of them transition without a per-case list. A paint-only frame runs no style stage and therefore
starts nothing; a transition never begins from a change that layout and paint cannot see anyway.

**What an interrupted transition does.** It continues from the value currently displayed, not from
the value the previous transition started at. The bridge samples the running entry for that property
and uses the sample as the new "from", so retargeting a property mid-flight does not jump backwards
to the old origin. The running entry is then superseded, which `start_transition_values` already
does through `stop_target_property`.

**Baseline and retention.** A node's first observed style is its baseline, not a change: the initial
style never transitions, which is what CSS specifies. The bridge keeps one `ComputedStyle` snapshot
per node, but only for nodes that actually declare a transition with a non-zero duration, so a large
static tree does not pay a full computed style per node for the animation system. Two consequences
follow and are accepted:

- A transition declaration that appears in the *same* style change as the property change has no
  baseline, so it starts on the next change instead of that one.
- A snapshot is dropped when its node leaves the rendered tree (removed, `display: none`,
  `visibility: hidden`) or stops declaring a transition. Coming back re-establishes the baseline
  rather than animating the gap, matching how paint and hit testing treat the same node.

A zero duration starts no entry. The new computed value is already the final value, so an entry
would only leave a settled fill behind; CSS gives a zero-duration transition no run either.

**Only a changed property is retargeted.** The host runs the style stage on every frame with style
or layout work, so the bridge sees a running transition's node many times. A property whose
computed value did not change since the last stage keeps its entry; continuing "from the displayed
value to the unchanged target" instead restarted it every stage, so a transition converged
geometrically (about 63 percent of the way after a full duration, still short after twice that)
and never finished. Pinned by `transition_wiring`.

**The first frame shows the first value.** A transition starts inside the style stage, after that
frame's tick, so the frame that applies the change has no sample and would paint the destination
style, then jump back to the start on the next frame. `FramePipeline::sample_started_animations`
samples the new entries at zero elapsed time and marks their targets paint-dirty, so that frame
paints the start value. Colour channels interpolate premultiplied (CSS Color 4), so fading in from
`transparent` keeps the colour instead of passing through a darker one.

**`box-shadow` transitions** (#462). A shadow list interpolates layer by layer (`animation/shadow_interpolation.cpp`):
offset, blur and spread as lengths, colour premultiplied. A shorter list is padded with transparent
zero shadows that take the `inset` flag of their partner, so `none` fades a shadow in or out. A pair
whose `inset` flags differ, a `currentColor` layer or a value the parser does not read keeps the
discrete switch at 50 %. The interpolated value goes through the same overlay as every other property,
so the shadow's reach is re-synced each frame and damage covers the previous, wider reach
(`frame_pipeline_shadow_damage`).

**`clip-path` shape animation** (#674, ADR-068 slice 6). Two shapes of the same function interpolate
component by component (`animation/clip_path_interpolation.cpp`): `inset()` its four edges and four
corner radii (a side without `round` blends from square corners), `circle()`/`ellipse()` the radii and
the centre, `polygon()` every vertex when both have the same vertex count and fill rule. The reader
works on the unresolved text because the animation layer has no reference box: a percentage stays a
percentage and the paint-time parse resolves both ends against the node's own box. A radius is clamped
at zero when the progress overshoots. `none` against a shape, two different functions, polygons of
different size or fill rule, px against a non-zero % (CSS would need `calc()`), `url()`, `path()` and
anything unread keep the discrete switch at 50 %. `clip-path` is in `paint_dirties_subtree`, like
`opacity`, because it clips every primitive of the subtree. The paint pass reads `clip-path`
(issue #615), so an animated shape re-dirties and repaints its subtree; the end-to-end check is
`clip_path_animation` (a polygon morph sampled from keyframes at fixed steps, five frames compared
pixel for pixel with the CPU reference on the real renderer) plus `paint_clip` emission tests; hit testing follows the synced shape, so an animated shape moves the hit area with it.

**`transform` animation** (#1068). Two function lists with the same functions in the same order
interpolate argument by argument (`animation/transform_interpolation.cpp`), so `rotate(0deg)` to
`rotate(360deg)` turns through the circle (the library Spinner); `none` pairs with the identity of the
other side (`scale` 1, the rest 0) and a unitless zero pairs with any unit. Lists of different shapes
would need matrix decomposition and keep the discrete switch at 50 %, as do `matrix()` and anything
unread. The paint view then blends the per-tick matrices in the frame pipeline as before.

**Transitions are not named animations** (#1068). A running transition is stored with the placeholder
keyframes name `transition`. `sync_style_animations` and `apply_style_play_state` reconcile only
`AnimationKind::Animation` entries by name: before the fix, a sheet with any `@keyframes` rule made the
style stage see every transition as an animation the style no longer declared and stop it on the next
sync, which is why `gallery_golden_form_plan_mid` changed when the library sheet gained a keyframes
rule. Separately, the paint pass seeds its child content matrix from the painted world matrix of every
node, not only of an overridden one, so an animated transform under an untransformed ancestor paints at
its real position.

**Cost.** The style stage is change-driven, so this walk never runs on a paint-only frame. It
resolves one computed style per rendered node, which the stage already does twice (scene sync and
interaction sync); the snapshots are the only retained memory, bounded by the transition-declaring
node count, and the map's nodes are reused across syncs.

## 10. RuntimeLoop bridge

`tick_animations(runtime, loop, dt)` ticks the runtime and requests a frame when either:

- `result.keep_awake` is true, or
- at least one animation finished on this tick.

Paused-only, settled-fill-only, and idle ticks request nothing. A finishing tick requests one final
frame so the last sample can be rendered. The bridge returns the full `AnimationTickResult`; callers
still decide how to apply samples and overlay styles.

`ui/frame_pipeline.hpp` (`tessera_frame`) composes the bridge with dirty collection and damage:

- `tick(root, dt)` ticks through the bridge, marks each sampled target with the dirty domains of its
  declarations, collects the dirty pass, and reports `needs_style`/`needs_layout`.
- The caller resolves style/layout; those stages mark paint/render dirty.
- `finish_frame(root)` re-collects paint/render dirty, updates `DamageTracker`, and returns a
  normalized `RedrawPlan`. An empty plan means no frame; area/count overflow is normalized to one
  full-target scissor.

The pipeline clears the damage accumulator at `tick`, so extra damage must be added after `tick` and
before `finish_frame`.

## 11. Reduced motion

`AnimationRuntime::set_reduced_motion(true)` applies the OS/accessibility preference to future
starts:

- Opacity-only keyframes clamp to **120 ms**.
- Delay becomes zero, iterations become one, and direction becomes `normal`.
- Any keyframes containing a non-opacity property become instant (`duration = 0`).
- Fill, play state, and easing are preserved.

`SpringRuntime::set_reduced_motion(true)` snaps new springs to their target and snaps on retarget
instead of integrating. Turning it on also snaps springs already running (they finish on the next
tick). Callers drive the animation runtime's setter from
`style::MediaContext::prefers_reduced_motion`; the frame pipeline mirrors that flag onto its springs.

### Spring ownership in the frame pipeline

`FramePipeline` owns the `SpringRuntime` (`FramePipeline::springs()`, `AppHost::springs()`); start
and retarget a style-property spring there with `SpringAnimationInput{target, property, from, to}`.
Each `tick`, after the CSS animation runtime and before dirty marking, the pipeline:

1. copies `AnimationRuntime::reduced_motion()` onto the springs;
2. drops springs whose target node is no longer in the tree (no completion callback);
3. ticks the springs with the same `dt` and merges their samples, `finished` ids, dirty bits and
   `keep_awake` into `FrameTick::animation`, so dirty mapping (`dirty_for_declarations`) and paint
   interpolation treat them like any other sample;
4. calls `RuntimeLoop::request_frame()` while a spring runs and once on the settling tick. A settled
   spring requests nothing, so static UI still idles with zero presents.

The policy applies at start/retarget time. Changing the preference does not retroactively rewrite
entries that are already running; restart or re-sync style animations when the preference changes.

## 12. Reentrancy contract

Completion callbacks run on the tick call stack. They may call back into the same runtime, with these
guarantees:

| Callback action | Result |
|---|---|
| `clear()` | Removes finished fills and all active entries; no stale samples are returned. |
| `stop(other_id)` | Drops that entry and its sample from this tick. |
| `stop_target_name(...)` | Removes its fill and any matching active entries; no stale fill sample. |
| `restart(finished_id)` | Revives the fill at zero; this tick samples zero, not the old final value. |
| `start(same target/name)` | Supersedes the finished fill; this tick samples the new animation at zero. |
| `start(new target/name)` | Adds a new entry; this tick samples it at zero while unrelated fills remain. |

Callback order follows finished-entry order. Each callback receives the id that finished. Do not
destroy the runtime from inside a callback; use `clear()` or `stop` instead.

### Completion events (animationend / transitionend)

`AnimationInput::on_complete` runs inside `tick`. Host and app code should instead register an
`AnimationEventListener` with `add_event_listener` (remove with `remove_event_listener`). `tick`
only queues an `AnimationEvent` for each naturally finished entry (`id`, `target`, `kind`,
`name`, `property`, `elapsed`); nothing is invoked from the tick loop's mutation.
`FramePipeline::tick` calls `dispatch_events()` after style/dirty collection, and requests a frame
when a listener left animations running.

- `name` is the `@keyframes` name for `AnimationKind::Animation` and the property for
  `AnimationKind::Transition` (set by `start_transition*`); `elapsed` is the active time
  (`duration * iterations`, delay excluded, the reduced-motion clamped value when clamped) for an
  end event, the active time reached for a cancel, the iteration boundary for an iteration.
- `AnimationEvent::phase` is one of `Run` (transitions only, at `start`), `Start` (delay elapsed),
  `Iteration`, `End`, `Cancel`. A paused or frozen entry reports nothing until it advances.
- Events are queued, at most `kMaxPendingAnimationEvents` (256) at a time, in a reserved buffer;
  the newest beyond it are dropped and counted (`dropped_events()`). The events of one `tick` are
  sorted by the time they happened, ties by entry id. `stop*`, `restart*` and supersession (same
  target/property transition, same name animation) of an unfinished entry queue a `Cancel`;
  `clear()` is a reset and queues nothing; a finished fill removed later is silent. An event
  already queued by a finished entry still dispatches.
- Reduced motion clamps timing at start (zero delay, one iteration), so a clamped animation still
  fires `Start` and `End`, and no `Iteration`.
- Dispatch swaps the queue with a second reserved buffer and snapshots the listeners, so a listener
  may start, stop or restart animations and add/remove listeners; a listener removed earlier in the
  same dispatch is skipped; a nested `dispatch_events()` is a no-op. `FramePipeline::tick` then
  hands each event to the scene (bubbling) through the hook overload. New animations are ticked next
  frame. The TSX surface is
  [`common-and-events.md`](../specs/jsx-intrinsics-v1/common-and-events.md) section 5 (#1318).

## 13. Overlay and dirty domains

`apply_animation_result(style, result, target)` applies samples for one target. Later declarations
for the same property win. `collect_animation_declarations(result)` groups declarations by target.
`dirty_for_declarations` maps properties to `Dirty` bits:

- opacity/color-ish properties (including `border-*-color`) -> paint/render; `opacity` is the one
  property whose effect composites the whole subtree, so the frame pipeline additionally marks the
  target's descendants (`declarations_dirty_paint_subtree`, paint-pass.md section 14.1);
- layout-affecting properties -> layout/paint/render;
- transform-only effects -> paint/render.

The tick result already contains the union of dirty domains from the post-callback samples.

## 14. Tests

| Executable | Coverage |
|---|---|
| `animation_runtime` | start/tick/finish, callbacks, stop/clear, wake, dirty |
| `animation_fill` | retained finals, no wake/repeat callback, supersession, cleanup |
| `animation_pause` / `animation_pause_name` | held samples, no wake, idempotent target/name counts |
| `animation_stop` / `animation_stop_name` | target/name removal, paused entries, no callbacks |
| `animation_restart` / `animation_restart_id` | active reset, fill revival, callback repeat, isolation |
| `animation_state` | active/settled counts by target/name |
| `animation_play_state` | computed-style pause/resume of active names |
| `animation_ensure` | idempotent style starts, fill skip, play state |
| `animation_sync` | add/remove reconciliation, `none`, invalid no-op |
| `animation_loop` | frame requests for active/finishing work, sleep for paused/fill/idle |
| `animation_callback` | callbacks see fills, clear/stop wins, same-name/property supersedes |
| `animation_tick_reentrancy` | post-callback samples and dirty domains |
| `animation_event` | queued/dispatched end events, stop/supersede never end, reduced motion, reentrant listeners |
| `animation_lifecycle` | run/start/iteration/end/cancel phases, elapsed values, ordering inside one tick, the 256 bound |
| `animation_scene_events` | bubbling scene delivery from `FramePipeline`, payload seconds, drop counter |
| `animation_reduced_motion` | opacity clamp, instant non-opacity, spring snap |
| `animation_pipeline` | parse -> lookup -> start -> tick -> overlay |
| `animation_style` | longhands, shorthand fallback, paused starts, invalid input |
| `frame_pipeline` | animation -> target dirty, needs-style/layout, damage/redraw plan, full-redraw normalization, idle skip |

## 15. Deferred

- `@starting-style` entry transitions, `display`/`visibility` exit transitions, `interpolate-size`,
  `offset-path` and non-sRGB colour interpolation (section 17).
- `animation-composition` across iterations and for lists other than `transform`, numbers, lengths
  and colours (section 17).
- `view()` phases, named timelines/`timeline-scope`, and per-ancestor scrollers beyond the
  section 18 root-scroller subset (issue #1721).
- View transitions and shared elements.
- Declarative `useAnimatedValue` code generation.
- Runtime policy changes that retroactively clamp already-running animations.
- Cross-target shared-element coordination.

## 16. Render interpolation between ticks

The animation runtime advances in fixed steps; render frames may fall between them. V1 smooths
that with a paint-only interpolation of `transform`, `opacity`, color and the string-valued paint
properties (`box-shadow`, `text-shadow`, `clip-path`, `background-image`, `filter`,
`backdrop-filter`, `mask-image`)
(`ui/frame_interpolation.hpp`, `ui/frame_pipeline.hpp`; the loop contract lives in
[`game-loop.md`](game-loop.md) section 3.1.1). The runtime itself is unchanged: samples stay
per-tick, and simulation state is never mutated by the renderer.

- `FramePipeline::tick(root, dt, alpha)` runs the normal animation tick, then captures the
  paint-visible declarations of `result.animation.samples` into a `PaintSample` per target and
  rotates the previous/current pair. `alpha` is `runtime::interpolation_alpha(...)` for the render
  about to happen; it affects only paint, so dirty domains and damage are identical for every
  alpha, and the two-argument `tick(root, dt)` (no alpha) never interpolates — it paints the
  authoritative state, which keeps callers that do not drive the render rate unchanged.
- `interpolation_view()` blends the pair (`lerp(previous, current, alpha)`) and returns an
  `InterpolationPaintView`, a read-only `paint::PaintView` the paint pass applies to a local style
  copy and to the painted transform. `Node::bounds()/transform()`, damage and hit testing keep the
  tick geometry, so the runtime's overlays, dirty reporting, and `DamageTracker` need no changes.
- Only paint-visible properties are sampled: `transform`, `opacity`, `color`, `background-color`,
  `border-*-color`, `box-shadow` (issue #1731) and the remaining paint-only string properties
  `text-shadow`, `clip-path`, `background-image`, `filter`, `backdrop-filter` and `mask-image`
  (issue #1738), each carried verbatim and applied by `overlay_style`'s `set`, which invalidates
  the paint parse so paint re-reads the sampled text (and the derived `has_*` flags).
  `text-shadow`/`clip-path`/`background-image` blend through their animation interpolators
  between ticks; `filter`/`backdrop-filter`/`mask-image` have no interpolator and hold the current
  tick. Layout and text properties are never captured, which is why interpolation
  cannot request layout work. Color declarations — including `border-*-color` — map to
  `Paint | Render` in `dirty_for_declarations` (`is_layout_property` treats only border widths and
  styles as layout).
- While interpolation is active the frame is painted one tick "behind": alpha 0 repaints the
  previous tick's sample (continuous with what was on screen just before the tick), alpha 1 the
  current one. A property the current tick stops sampling is dropped rather than held, so a
  finishing animation snaps back to the caller's computed style.
- `finish_frame()` grows the accumulated damage by each transform-sampled node's painted box, so a
  damage-clipped repaint covers the space between the two tick positions. A reach-sampled node's
  damage covers the union of the synced outsets, this frame's summed reach (`box-shadow` +
  `text-shadow` + `filter` halo, issues #1731 and #1738) and the previous frame's, so a growing
  halo paints its new pixels and a shrinking one clears its old ones. `clip-path`,
  `background-image`, `backdrop-filter` and `mask-image` never reach past the node's box, so their
  interpolated frames repaint through the ordinary paint-dirty damage.
- Tests: `fixed_step` (alpha at 0/0.5/1 and clamping), `frame_pipeline_style_sync` (sample capture,
  value/color/transform blending, layout-not-sampled, skew hold, determinism),
  `frame_pipeline_overflow` (scripted two-tick paint at 0/0.5/1, tick-geometry hit testing, damage
  coverage, settled idle, disabled switch), `animation_pipeline` (color-only dirty domains).

## 17. Composition and transition behavior (issue #1313)

**`animation-composition`** (`replace`, `add`, `accumulate`, one word per `animation-name`, cycled).
`parse_style_animations` applies the list on top of the longhand or shorthand parse, so `AnimationSpec`
and `KeyframeTiming` carry a `Composition`. The runtime composes at sample time (`composition.cpp`):

- The underlying value of a property is the latest value an earlier sample of the same target gave
  it in the same tick, so animations stack in start order; with none, it is the computed value
  captured when the entry started (`AnimationInput::base`, filled by `start_animation` from the
  un-animated computed style). Capturing at start is the simplification: a computed value that
  changes while an `add` animation runs is not re-read.
- Numbers and lengths of one unit sum for both modes; a unit mismatch or a keyword falls back to
  replace. Colours add on premultiplied components, clamped. `transform` differs: `add` appends the
  effect's functions to the underlying list, `accumulate` sums matching `translate*`, `rotate*` and
  `skew*` functions and combines `scale*` as a + b - 1 when both lists have the same functions in the
  same order, and appends otherwise.
- Not done: accumulating across iterations (`iteration-composite` is a keyframe-level web feature we
  do not have), a per-keyframe `animation-composition`, and composition of filters and shadows.
- Tests: `animation_composition`.

**`transition-behavior`** (`normal`, `allow-discrete`; also a word of the `transition` shorthand, where
the longhand wins). `TransitionSpec::allow_discrete` gates `start_style_transitions`: a change CSS
calls discrete (a keyword to a non-colour keyword, or `auto`, `content` and the other intrinsic sizing
keywords against a length) starts no transition under `normal`, so it applies at once, and under
`allow-discrete` it flips at 50% like every other uninterpolable value. Values the interpolator does
not handle yet but CSS interpolates (filter lists, multi-value shorthands) are deliberately not
classified as discrete and keep their 50% flip (issue #1317). A `visibility` sample stays `visible`
for the whole run when either end is visible. Tests: `transition_behavior`.

**Not implemented, and why**

- `@starting-style`: needs a prepared-sheet item kind (so a blob format bump and regenerated blob
  goldens), a second cascade per node for the starting style, and a first-style baseline in
  `StyleBridge` that today deliberately starts nothing. The block is parsed and ignored.
- `display` and `visibility` transitions: `StyleBridge` skips nodes outside the rendered tree, so
  a node that hides stops being tracked before an exit transition could run. Allow-discrete on those
  two needs a retention rule in the scene (keep the node rendered until its transitions settle).
- `interpolate-size` and `calc-size()`: needs the resolved intrinsic size from layout at transition
  start. Until then `height: auto` to a length is discrete.
- `offset-path`, `offset-distance`, `offset-rotate`: a motion-path model (path sampling and a
  transform contribution) with no paint consumer yet.
- Interpolation in `oklch`, `oklab`, `lab`, `lch` and `color-mix(in <space>)` between keyframes:
  depends on the colour work of #1309; `interpolate_color` stays sRGB.
- Animating custom properties (#1307) and `will-change` (parse-only decision, #967, #1014).

## 18. Scroll-driven entries (issue #1721, slices 1-3)

The runtime's time source is no longer only the clock. An entry bound to a `ScrollTimeline`
(`AnimationInput::timeline`, borrowed like `property_registrations`) derives its elapsed time from
the timeline's progress on every tick; `dt` never advances it. Slice 2 wires `scroll()`; slice 3
adds `view()` (per-subject cover) on the same machinery. Named timelines, `timeline-scope` and
`animation-range` remain later slices.

`ScrollTimeline` is scene-free: an axis plus per-axis offset/viewport/content floats.
`progress()` is `offset / max(0, content - viewport)` clamped to `[0, 1]` (unscrollable or
poisoned extents yield `0`; non-finite fields sanitize to `0`). Pure stored floats — bit-identical
progress for identical inputs — and `epoch()` increments only on an actual progress change.

**The mapping rule** (one multiplication, in `runtime_scroll.cpp`): progress spans the whole
effect, delay included.

- Finite: `elapsed = progress * (delay + duration * iterations)` (0 = delay window, 1 = end;
  a negative delay shrinks the span; a non-positive total pins at `0`).
- Infinite: `elapsed = delay + progress * duration` (scrubs the first iteration only).
- Poisoned timing collapses to elapsed `0`; clamped to `[0, ∞)`, never NaN.

The derived elapsed feeds the unchanged `sample_keyframes_into`, so delay, direction, fill and
easing behave exactly as for a clock-driven entry.

**Tick semantics for a bound entry:**

- Never finishes by clock while bound (scrubbing back must re-sample); progress `1` samples the
  end state each tick. Unbinding is `stop()`.
- No progress events: scrubbed entries emit no Start/Iteration/End (elapsed is not monotone).
- Paused entries are frozen: progress changes are ignored (the cached sample re-emits, no wake);
  on resume the next tick jumps straight to the current progress. Play-state wins, as in CSS.
- Wake: `keep_awake` only on ticks where the derived progress actually moved (epoch crossed);
  a settled offset lets the pacer idle (P19). `restart()` keeps the binding (re-stamps epoch).
- Cache: a scrub entry re-samples every unfrozen tick (allocation-free per the P3 retained
  discipline). The settled-progress cache-reuse optimization is deliberately skipped:
  correctness first; `emit_sample` reuse interacts with composition counts.

**Slice-2 wiring.** `parse_animation_longhands` accepts `none | scroll() | scroll(x) | scroll(y)`
(list cycles over the names); named timelines and `scroll(block|inline)` reject the whole list,
like any bad longhand. The `animation` shorthand never carries a timeline (it resets to `none`).
`AnimationSpec::{timeline_axis,timeline_bound}` carries the binding; `start_animation` resolves it
through the borrowed `ScrollTimelinePair` (`timeline_for_axis`), so `scroll(x)` and `scroll(y)`
scrub in one frame. The `FramePipeline` owns one timeline per axis (`frame_scroll_timeline.hpp`),
synced from the shallowest registered scroll container under the scene root before every tick
(floats only, no scene walk); with no container the timelines keep their metrics (progress `0`
fresh). A restyle whose timeline no longer matches a running entry stops and restarts that entry.
A settled scrub sample is `held` (like a settled fill), so the pipeline does not re-dirty its node
or call `request_frame` for it. They outlive entries because they live in the pipeline while the
runtime lives in the host whose `Impl` declares `animations` before `pipeline` (destruction is
reverse-order), and entry borrowing follows that contract.

**Slice-3 wiring (`view()`).** Grammar adds `view() | view(x) | view(y) | view(block) |
view(inline)`; the engine is writing-mode-free, so block/inline map to the physical Y/X axes
(`scroll(block|inline)` grammar is unchanged and still rejected). `AnimationSpec::timeline_kind`
(`None|Scroll|View`) rides beside `timeline_axis` (both kept for the slice-2 consumers);
`TimelineBinding{scroll, view}` is the borrowed bundle every start/ensure/sync resolves through.
`ViewTimeline` wraps one `ScrollTimeline` and feeds it synthetic cover metrics: with offset
`s + v - a` (scrollport start + extent - subject start), viewport `v`, content `2v + t`, the
wrapped rule yields cover progress `(e - a)/(v + t)` clamped to `[0, 1]` — 0 when the subject's
start first meets the scrollport's end (A), 1 when its end leaves the scrollport's start (D).
The pure phase algebra (`view_phase_progress`, CSS Scroll-Driven Animations 1) defines
entry = A..B, contain = B..C, exit = C..D, entry-crossing = A..C, exit-crossing = B..D
(B = subject end at scrollport end, C = subject start at scrollport start); an oversized subject
collapses contain to a step at its B/C crossing, never NaN. Production binds Cover only:
`animation-range` (needed to select entry/exit/contain ranges) stays a later slice.

The `FramePipeline` owns one heap-stable ViewTimeline pair per animated node
(`frame_view_timeline.hpp`, `unique_ptr`s so vector growth never moves a pair an entry borrows).
The style bridge asks through a dedicated resolver (context = the pipeline); `sync_view_timelines`
runs before the tick beside the root sync: it resolves the stored ids through the retained tree
lookup, walks each subject's parent chain to its nearest scrollable ancestor (O(depth); none =>
the root box as viewport in world coordinates), accumulates bounds in that ancestor's content
space, and writes both axes. Reparenting is picked up next frame with no restyle. A node that no
longer resolves is stopped (`stop_target`) BEFORE its pair is pruned; a parked (`!rendered()`)
node freezes (progress and epoch untouched, samples held). Settled samples, wake and held
discipline are identical to slice 2 (same epoch rule; pinned 0-allocation retained tick).

Tests: `scroll_timeline`, `scroll_timeline_wake`, `animation_longhand`, `scroll_css`
(slices 1-2), `view_timeline` (phase algebra) and `view_css` (pipeline scrub, rebind, removal).

# Animation runtime: Style reconciliation, loop bridge and reduced motion

Part of the [animation runtime design](README.md). Sections 9 to 11; the heading numbers, levels and order are the original ones. Status and scope are in the
[index](README.md).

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

### When the node goes away

An entry ends when its node leaves what CSS would render, so that a looping animation on something
nobody can see does not keep the loop awake:

- **Removed from the tree.** `FramePipeline::tick` stops every entry, fills included, whose target is
  no longer under the root, as it already did for springs. The check runs only when
  `scene_identity_epoch` moved. It happens at the tick, so a node moved within one frame keeps its
  animations, and one attached again in a later frame starts them anew. Every target of the
  pipeline's runtime is therefore a node id: an entry started on any other id is stopped too.
- **`display: none`, or hidden by the program** (`set_visible(false)`). The style bridge stops every
  entry of the node and its descendants; showing it again starts the declared animations anew.
- **Persisting.** `visibility: hidden` and a parked subtree (ADR-087) are still in the tree and keep
  their entries.
- **Unseen.** A looping, clock-driven entry that shows nothing (below a parked node, or in a
  `visibility: hidden` subtree and changing paint only) is marked `unseen`: it keeps its clock but
  does not wake the loop or dirty its node. A parked node's own box is still painted, and a hidden
  box keeps its place, so an animated size there keeps running. The pipeline decides this in
  `finish_frame`, after style and parking, and requests a frame when an entry is shown again. The
  next tick advances it by the whole gap and reports at most one `animationiteration` for it.
  Finite entries run on and end as usual. Iteration events of an unseen entry wait for a frame that
  something else asks for.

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

**Inherited `color`.** A transition is a paint sample on its own node, so a descendant that only
inherits `color` would show the new value at once. Restyling it every frame was rejected (it costs
the whole subtree per frame); instead the bridge starts a transition on the descendant with the
ancestor's timing, from the value on screen (`style_bridge_inherit.cpp`), which the frame samples and
damages like any other. Nodes under a `color` transition are therefore snapshotted too. The computed
style does not record whether a value was inherited, so a node qualifies when its `color` made
exactly the ancestor's change; the resulting deviation is in
[`animation-v1.md`](../../specs/animation-v1.md) section 1.1. These entries report no events.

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

**`z-index`** interpolates as an integer in keyframes and transitions: the blend rounds to the
nearest integer, halves towards +infinity (CSS Values 4 section 9), so the stacking order steps
through every level in between. An `auto` endpoint is not a number and switches at 50 %. Pinned by
`animation_overlay`.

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
node count (plus the subtrees of `color` transitions), and the map's nodes are reused across syncs.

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

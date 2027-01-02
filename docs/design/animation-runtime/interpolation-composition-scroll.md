# Animation runtime: Render interpolation, composition and scroll-driven entries

Part of the [animation runtime design](README.md). Sections 16 to 18; the heading numbers, levels and order are the original ones. Status and scope are in the
[index](README.md).

## 16. Render interpolation between ticks

The animation runtime advances in fixed steps; render frames may fall between them. V1 smooths
that with a paint-only interpolation of `transform`, `opacity`, color and the string-valued paint
properties (`box-shadow`, `text-shadow`, `clip-path`, `background-image`, `filter`,
`backdrop-filter`, `mask-image`)
(`ui/frame_interpolation.hpp`, `ui/frame_pipeline.hpp`; the loop contract lives in
[`game-loop.md`](../game-loop.md) section 3.1.1). The runtime itself is unchanged: samples stay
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

- A property that a `@keyframes` list declares without a 0% or a 100% keyframe gets that endpoint
  from the element's computed value when the animation starts (`opacity` 1 and transforms `none`
  when the style has none), as CSS Animations 1 section 3 does. A property with no value in the
  style and no such default still holds its one authored value.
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
keywords against a length, unless `interpolate-size: allow-keywords` resolves it below) starts no
transition under `normal`, so it applies at once, and under `allow-discrete` it flips at 50% like
every other uninterpolable value. Values the interpolator does not handle yet but CSS interpolates
(filter lists, multi-value shorthands) are deliberately not classified as discrete and keep their
50% flip (issue #1317). A `visibility` sample stays `visible` for the whole run when either end is
visible. Tests: `transition_behavior`.

**`visibility`** (issue #1313) needs no `allow-discrete`: it interpolates, `visible` for the whole
run when either end is. The style stage hides a node as soon as its computed style says so, so it
asks first (`style_apply::VisibilityHold`, answered by `StyleBridge::holds_visibility`): the node
and its descendants stay rendered while a `visibility` transition is running or about to start, and
the finishing sample dirties `Style` so the next style stage hides it. A `visibility: hidden` node
stays in the bridge walk (only `display: none` and program-hidden subtrees leave it), so it keeps a
before-change style and fades in when shown; keyframe animations still do not start there.
Readings:

- A descendant's own `visibility` transition does not hold it: V1 hides a whole subtree.
- A delayed `visibility` transition into `visible` shows the node at once.
- Under reduced motion `visibility` keeps the short duration of an opacity fade.

Tests: `visibility_transition`.

**Delay and retargeting.** A transition fills backwards as well as forwards, so it shows the
before-change value for the whole `transition-delay` (a step function has not jumped yet). A change
back to the value on screen stops the running transition, and `transition: all` retargets from the
displayed value like a named property.

**`interpolate-size`** (`numeric-only` initial, inherited; issue #1313). With `allow-keywords`, an
intrinsic sizing keyword endpoint of `width`/`height` (`auto`, `content`, `min-content`,
`max-content`, `fit-content`) resolves to the element's used value and the transition blends it with
the other px endpoint. The layout apply step stores the used content box on the node
(`Node::used_content_width/height`, computed from `LayoutBox::content_insets`), so it costs no
allocation and no second layout pass. Because the host runs layout before the style stage,
`StyleBridge` reads the after-change used box from the node on the change frame and keeps the
previous frame's box on its per-node snapshot for the before side; `TransitionEndpoints` carries the
pair into `start_style_transitions`. The box itself moves on the opt-in path the engine already
defines (element-transitions-v1 section 3.7): a node with `layout-animation: size | all` receives the
sampled declaration through `LayoutMotion::shape_style`; elsewhere a CSS layout-property transition is
still ignored and reported, as specified. When a transition starts in the style stage,
`FramePipeline::refresh_layout_animation_samples` folds its zero-time sample into that overlay and the
host lays out once more, so the opted-in node shows its from size on the first frame. The recorded
readings:

- The used value is the content box under `box-sizing: content-box` (the default) and the border box
  under `border-box`, matching what `width`/`height` mean.
- The keyword resolves once, at transition start. It is not re-resolved as the element's content
  changes mid-run; the endpoint is the animation's fixed destination.
- `calc-size()` is resolved only in its identity form `calc-size(<intrinsic-keyword>, size)`, which
  is the keyword. Any calculation that uses `size` in arithmetic needs used-value-time evaluation
  this engine does not model, so under `normal` it applies at once (and `allow-discrete` flips it at
  50%) rather than being approximated.
- A percentage or font-relative partner stays discrete: adding it to the measured px value would
  need the same layout context the measurement came from.
- Only `width` and `height` are measured; `min-*`/`max-*` stay discrete. A `@starting-style` entry
  has no previous rendered measurement, so an intrinsic keyword in its starting style stays
  discrete.

Tests: `transition_interpolate_size`, `transition_wiring`, `interpolate_size_golden`.

**`@starting-style`** (issue #1313). Rules inside a `@starting-style` block prepare with
`PreparedItem::starting_style`; the blob carries the flag (format 5, engine schema 8) and the static
stylesheet tables do too. `CompiledStyleSheet::compute_starting` (and the attached-sheet form)
computes the after-change style with matching starting-style rules applied in addition under the
normal cascade (specificity, layers, `!important`, source order), inheriting from the parent's
after-change style; `has_starting_style()` gates the work. `SceneStyleProvider::starting_style`
exposes it to `StyleBridge`, which tracks nodes observed in the rendered tree only while the sheet
has a starting-style rule. A node's first style after entering the rendered tree (newly inserted,
or rendered again after leaving it) starts its declared transitions from its starting style to its
after-change style; a node that stayed rendered keeps the after-change baseline. The starting block
never applies to the after-change style and is never memoised. Rules nested under `@media`,
`@supports`, `@layer`, `@scope` and `@container` keep the flag. Tests: `starting_style`,
`static_stylesheet`, `stylesheet_blob`.

**Colour interpolation outside sRGB** (issue #1313). `color_interpolation_space` (`color.hpp`)
follows Chromium (measured on 159): two legacy colours (hex, named, `rgb()`/`hsl()`/`hwb()`,
`transparent`) blend in sRGB, and any pair with a modern colour blends in `oklab`, two `oklch()`
colours included. A computed colour prints as `rgb()`, so the typed value carries
`Unit::ModernColor` when it was written in a modern syntax (or came from `color-mix()` or relative
colour syntax), and `start_style_transitions` rewrites such a pair as `color(srgb ...)` for the
sampler. Endpoints are already gamut-mapped to sRGB, so an out-of-gamut colour is approximate, and
a `light-dark()` result counts as legacy. Tests: `color_interpolation`, `transition_behavior`.

**`display`** (issue #1313). With `transition-behavior: allow-discrete`, a change to `none` keeps the
old value for the whole run (the other value holds for 0 < t < 1). The style stage holds the node
through the same `VisibilityHold` as `visibility` (only the node's own run counts), and the sampled
`display` reaches layout through `LayoutMotion`'s overlay on any node, so the box stays until the run
ends. A change from `none` applies at once; `@starting-style` covers the entry. Reduced motion keeps
the short duration of an accompanying opacity fade. A transition on `overlay` does not exist. Tests:
`visibility_transition`, `layout_animation_size`.

**Not implemented, and why**

- `calc-size()` arithmetic (for example `calc-size(auto, size * 2)`): only the identity form
  resolves (see `interpolate-size` above); evaluating `size` inside a calculation needs used-value
  arithmetic the engine does not model.
- `offset-path`, `offset-distance`, `offset-rotate`: the properties are not registered and the
  style sync and paint samples compose no motion transform. `path()` data could reuse the `d`
  parser (`path_data_from_text`) and `MotionPath`, which has no CSS consumer yet.

Animating registered custom properties (#1307) and `will-change` (parse-only) ship; see
[`stylesheet-property-status-v1.md`](../../specs/stylesheet-property-status-v1.md).

## 18. Scroll-driven entries (issue #1721, slices 1-3)

The runtime's time source is no longer only the clock. An entry bound to a `ScrollTimeline`
(`AnimationInput::timeline`, borrowed like `property_registrations`) derives its elapsed time from
the timeline's progress on every tick; `dt` never advances it. Slice 2 wires `scroll()`; slice 3
adds `view()` (per-subject cover) on the same machinery, and `animation-range` narrows either to a
part of its timeline. Named timelines and `timeline-scope` remain later slices.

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
like any bad longhand. The `animation` shorthand carries no timeline or range, so
`animation-timeline` and `animation-range` apply on top of it, the usual web form. Declaration order
is not tracked here: CSS would reset a longhand written before the shorthand. A bound animation with
no duration (`animation: rise linear both`) spans its whole range, like CSS `duration: auto`.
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
(larger than the scrollport) has C before B, so the phases read the earlier and later of the two:
entry = A..min, contain = min..max, exit = max..D; contain collapses to a step only when the sizes
are equal, never NaN.

**`animation-range`** (`animation_range.hpp`). One item is `normal` or `<start> <end>?`; an edge is
`normal`, a percentage, a `px` length, or a phase name with an optional offset, and a lone phase
start ends at that phase's 100%. `range_progress` maps the timeline's stored distance (scroll offset,
or travel from A) onto the range and clamps to `[0, 1]`, so outside the range the first or last
frame holds. A percentage or `px` with no phase is measured on the whole timeline; phase names on a
`scroll()` timeline read as the whole timeline. The runtime compares the ranged progress, not the
timeline epoch, so scrolling outside the range neither wakes the loop nor dirties the node. The range
is recomputed from stored floats on each tick and allocates nothing. A restyle that changes the range
restarts the entry. Not accepted: other units, `calc()`, `animation-range-start`/`-end`.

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

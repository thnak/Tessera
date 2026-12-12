# Declarative flow figures

Status: implemented sample slice on the motion-timeline work (ADR-135). This document
explains the declarative figure module under `include/tessera/ui/figure/` and
`src/ui/figure/`: how a flow chart is authored as data, compiled once into motion paths
and timeline tracks, painted without allocation, and hosted as ordinary node content
whose damage follows sampled state. Normative timeline behavior lives in
[`animation-v1.md`](../specs/animation-v1.md); this note covers the figure layer built
on top of it.

## Why

Marketing and documentation sites commonly animate a flow diagram with a hand-written
SVG or canvas script: boxes, connecting edges, a dot that travels along a route, timed
captions and highlights, all driven from `requestAnimationFrame`. That model assumes a
JavaScript engine and a per-frame callback that owns the whole diagram. Tessera rules
both of those out:

- There is no JS runtime in a production app (ADR-024, native-first boundaries). A
  figure cannot ship a script that mutates DOM or canvas at 60 Hz.
- Animation is declarative and sampled by the fixed-step loop, not started or advanced
  through imperative per-frame callbacks (ADR-090, no imperative animation APIs).

The figure module keeps the authoring experience declarative by making the figure
itself data. A spec records geometry, a task schedule and timed cues; the builder
compiles that data into `Timeline` tracks plus `MotionPath`s, so the same authored
figure is driven by the engine's existing fixed-step sampling and reduced-motion
policy. Nothing in the figure layer reads a clock, allocates on the paint path, or
needs a platform-specific render loop.

Type names avoid collisions with the existing `Timeline` widget and the generic
`Task`/`Cue` terms elsewhere in the UI layer: everything here is prefixed `Flow*` and
lives in `tessera::ui::figure`.

## The authoring model

A figure is a [`FlowFigureSpec`](../../include/tessera/ui/figure/flow_figure_spec.hpp):
an intrinsic pixel size, an optional total duration and trailing hold, a theme, and
five collections.

| Struct | Role |
|---|---|
| `FlowNodeSpec` | A box in figure-local pixels with an id, a label (wrapped to the box width when it does not fit, see Text below), label alignment, and per-node overrides for corner radius, fill, border and label colour. |
| `FlowEdgeSpec` | A directed connection (`from` → `to`) with a route kind, optional explicit waypoints, colour/width overrides, and an optional reveal window and easing. |
| `FlowTaskSpec` | A travelling dot: a list of `FlowStepSpec`s, a start time, label, colour and radius. |
| `FlowStepSpec` | A dwell at node `at`, a hold, an optional travel duration, an optional `via` edge and travel easing. |
| `FlowCueSpec` | A timed caption bubble attached to a node or a free position, with a half-open window and fade-in/fade-out. |
| `FlowEmphasisSpec` | A highlight or expanding ring on a node over a time window. |

Every authored id is a `std::uint32_t` with `0` (the matching `kNoFlow*` constant)
meaning "unassigned". The theme supplies defaults for colours, radii, border width,
edge width, font size, `task_speed` (path units per second) and the reveal stagger.
Per-node, per-edge and per-task overrides are `std::optional` or a zero width so an
explicit value and an unset value stay distinguishable.

[`FlowFigureBuilder`](../../include/tessera/ui/figure/flow_figure.hpp) is a stateful
convenience wrapper: `add_node`, `add_edge`, `add_task`, `add_cue` and `add_emphasis`
accept a spec, assign sequential ids when the caller leaves them `0`, advance their
counters past any explicit id, and return the assigned id. Codegen can therefore emit
builder calls and record returned ids without inventing its own numbering.
`build_flow_figure` accepts a whole spec for callers that already own the data. Both
end in the same compile step.

## Compilation

`build_flow_figure` returns `std::expected<CompiledFlowFigure, FlowFigureError>`.
Failures are values, never exceptions or half-built figures; `FlowFigureError` carries
a `FlowFigureErrorCode`, a `ref` id where meaningful, and a `message`. The codes cover
`EmptyFigure`, duplicate node / edge ids, `UnknownFlowNode`/`UnknownFlowEdge`,
`InvalidBox`, `InvalidTiming`, `NonFiniteValue`, `AmbiguousRoute`,
`NoRouteBetweenSteps` and `NoRouteGeometry`.

Compilation proceeds in dependency order:

1. **Ids and validation.** Raw specs may leave ids `0`; the compiler resolves them,
   then indexes nodes and edges by id. Node boxes must be finite and have positive
   width and height. If the figure size is zero, it is derived from the bounding box
   of all nodes.
2. **Routes.** An edge with explicit waypoints uses them verbatim. Otherwise
   `Straight` picks the source side facing the target centre and connects to the
   target's facing side at centre height; `Orthogonal` leaves the source on that
   facing side, bends at the mid-gap x, enters the target side, and collapses to the
   same two points when the centres share a y. Every route needs at least two finite
   points and non-zero length. The route is wrapped in a
   [`MotionPath`](../../include/tessera/ui/animation/motion_path.hpp) and flattened
   once to a dense polyline; the flattened copy and cumulative sub-path lengths are
   retained on `CompiledEdge` so paint never needs to flatten again.
3. **Task schedule.** A task with no steps is rejected. For each step except the
   last, the compiler resolves the traversed edge (`via` when given, otherwise the
   unique edge from this step's node to the next, with `AmbiguousRoute` if several
   match and `NoRouteBetweenSteps` if none), adds the current hold to get the
   departure time, and sets travel to the explicit `travel` when positive or
   `max(min_travel_seconds, edge_length / task_speed)` otherwise. Arrival is
   departure plus travel; the next step starts there. The final step contributes only
   its hold. Because reveal derivation and total duration both depend on the resolved
   schedule, legs are computed before any `Timeline` track exists.
4. **Edge reveals.** A non-empty explicit `reveal` window wins. Otherwise the
   earliest task leg traversing the edge supplies `[depart, arrive]`. Otherwise the
   edge is revealed in declaration order on a stagger:
   `begin = index * theme.reveal_stagger`,
   `end = begin + max(theme.reveal_min_seconds, edge_length / task_speed)`.
5. **Duration.** `content_end` is the maximum of every task's end, every cue and
   emphasis window end, and every resolved edge reveal end. The timeline duration is
   `max(content_end + spec.hold, spec.duration)`; a non-positive result falls back
   to 0.25 s.
6. **Tracks.** The compiler adds one `ScalarTrack` per edge reveal (`0 → 1` over the
   reveal window with the edge's easing) and one per task leg (`0 → 1` over
   `[depart, arrive]` with the step's travel easing). The resulting
   `CompiledTaskLeg` stores the edge index, progress track and departure/arrival so
   sampling needs no lookup.
7. **Text.** [`measure_labels_and_cues`](../../src/ui/figure/flow_figure_labels.cpp)
   measures every node label and cue bubble once, using
   `FlowFigureBuildOptions::measurer` or the deterministic `StubTextMeasurer` when
   none is supplied. Labels wrap greedily through that measurer when they exceed their
   box (words are never split; hard newlines are kept), storing per-line rects the
   painter emits one run per line; a label that fits keeps the single-run form. Cue
   bubbles anchor above/below/left/right of the target (or a free position), wrap to
   the figure width, and are clamped to the figure size. Task labels stay single-line
   (they ride a moving dot with no box to wrap into). Measurement can be disabled for
   tests. Paint later consumes only the stored rects and strings.

The compiled result keeps the theme and size, the resolved nodes and labels, the
edges with their flattened routes, the tasks with their legs, the cues with their
placed bubbles, the emphasis list, and the `Timeline` itself
(`CompiledFlowFigure::timeline`).

## Painting

[`paint_flow_figure`](../../include/tessera/ui/figure/flow_figure_painter.hpp) reads
the compiled figure and a timeline at its current time and paints into a `PaintSink`
([`paint_sink.hpp`](../../include/tessera/ui/paint/paint_sink.hpp)) in a fixed order:

1. Full edge tracks in the track colour, so the whole route is visible before it
   activates.
2. Revealed prefixes in the active colour, walking the flattened polyline and
   stopping exactly at `progress * length`.
3. Node fills (solid, or the node's gradient fill when it has one), then the pattern
   fill (the node's pattern asset tiled in square cells, edge cells sampled through an
   explicit uv crop so they clip rather than stretch; `ImageDraw.uv` is the small sink
   addition that makes this possible without a pattern primitive — its GPU honouring is
   pinned by the lavapipe pixel test `flow_pattern_uv_gpu`), then media:
   a node's image or vector asset fills its box, and an attached chart surface (below)
   paints over that. The gradient fill is authored in TSX too: `gradient="linear"|"radial"`,
   a `stops` string of `offset:#rrggbb[aa]` entries (at most 32, the sink cap), `angle` for
   linear and `cx`/`cy`/`rx`/`ry` for radial; the combination is validated at lowering and
   again at codegen, which emits a `FlowGradientFill` into the node spec. Node borders come after the media (rounded; the border is
   skipped when the theme width is zero).
4. Node labels, when text is enabled.
5. Emphasis: `Highlight` draws a static rounded ring; `Ring` grows outward and fades
   as its window progresses.
6. Task dots, drawn as small filled rects of `2 * radius`, above nodes and edges, each
   followed by its label when it has one: the text is measured at build time and painted
   right of the dot (flipped to the left when the right edge would leave the figure).
7. Cue bubbles last, so captions sit above everything else, with their text inside.

Edges are drawn without a stroke primitive: each segment is stamped as overlapping
square fills at one-pixel steps, which keeps orthogonal and curved routes continuous.
Prefix drawing walks the build-time flattened polyline by cumulative length, so it
allocates nothing. Because all routes are flattened, labels measured and cue bubbles
placed at build time, the paint call performs no allocation and no text measurement.
The caller's `opacity` is folded into each colour by multiplying its alpha, and an
opacity of zero or an empty border box returns immediately.

Figure-local coordinates map 1:1 from `border_box`'s origin; the host node's paint
slot supplies the offset. The painter does not clip and does not reorder siblings, so
ordinary scene paint owns z-order.

`flow_task_point` samples one task without painting: before the first departure and
after the last arrival the dot rests at the corresponding node centre; between legs
it samples that leg's progress track and asks the `MotionPath` for the point.
Single-step tasks therefore sit on their node.

## Hosting and damage

[`FlowFigureHost`](../../include/tessera/ui/figure/flow_figure_host.hpp) is a
`NodePaintHook`, mirroring the simpler motion-figure host. `attach(node, figure,
player)` rejects a second figure on the same node, stores the entry, seeds the
player's visibility from `node.rendered()`, records an initial sampled state and
marks the node for paint and render. `detach` marks the node dirty and removes the
entry. `animating()` is true while any visible entry's player is playing.

Each `tick(dt)`:

- syncs `player.set_visible(node.rendered())`. That predicate already folds in the
  programmatic visibility gate and CSS `visibility:hidden`/`collapse`, so the host
  does not duplicate the check. A hidden player holds its time rather than jumping
  on re-show.
- advances the player by the same fixed-step `dt` the rest of the runtime receives.
- samples the whole figure into a `FlowFigureFrameState`: every task point, every
  edge reveal sample, every cue fade alpha and every emphasis segment alpha. The
  host compares that fingerprint with the previous tick's and marks the node dirty
  when it changed and time advanced, or when the player reports the final tick.
  Damage is therefore whole-frame: a frame where only a cue fades still repaints
  even if every dot is still.
- reports counts in `FlowFigureHostTick` (`advanced`, `finished`, `damaged`).

Interaction follows the `ChartSurfaceHost` precedent: the caller forwards world-space
pointer positions and the host maps them through the same view transform the painter used
(`flow_figure_view_transform`, the one source of truth for fit math). `node_at` resolves the
topmost figure node under a point; `click` additionally seeks the player to the earliest
moment any task rests at that node (a step's begin, or the previous leg's arrival), so a "jump
to step" interaction needs no extra plumbing in the host. `drag_to` scrubs proportionally
across the figure width (stateless: the caller owns the gesture and forwards every move).
Hover styling draws a static Highlight ring on the hovered node (host `pointer_move` /
`pointer_leave`, painter option `hover_node`), independent of the timeline emphasis.

A node can also borrow a chart surface: `attach_chart(node, node_id, surface)` paints a
[`ChartSurface`](../specs/chart-line-v1.md) into that figure node's box after its media and
under its border and label, via `paint_chart_surface`. The surface is not part of the compiled
spec — it is a runtime object that needs a device and a series, so it attaches at the host,
like `ChartSurfaceHost` attaches one to a scene node; the caller keeps it alive while
attached, and detaching paints nothing. The painter itself stays chart-free:
`FlowFigurePaintOptions.chart` is an optional function-pointer callback the host installs, so
`tessera_flow_figure` gains no chart dependency while `tessera_flow_figure_host` links
`tessera_chart`. There is no TSX prop for it, by the same reasoning.

Reduced motion is not reimplemented in the host. It delegates to the
`TimelinePlayer` ([`timeline_player.hpp`](../../include/tessera/ui/animation/timeline_player.hpp)),
whose `set_reduced_motion` seeks the timeline to its poster frame and pauses, so a
figure under reduced motion paints and holds a deterministic still frame.

## Determinism and testing

The figure layer adds no clock and no randomness. Everything is a pure function of
the timeline time, and the timeline is advanced only by explicit fixed-step
`tick(dt)` calls, so tests seek to fixed instants and compare results exactly.

The intended test shape follows the motion-timeline work:

- **Geometry and state unit tests** assert route points, leg schedules, reveal
  derivation, duration, cue placement, frame-state equality and host damage against
  hand-computed values.
- **CPU golden frames** at fixed seek times compare the rasterized output
  bit-exactly. Goldens paint with text disabled so they exercise figure geometry
  only and never depend on glyph rasterization.
- **Text layout** is asserted separately through recorded `TextDraw` runs (`rect`,
  `text`, `font_size`, `color`) from a recording `PaintSink`, which keeps label and
  cue placement deterministic without pixel-comparing glyphs.

Host behavior is tested against real scene nodes, as the motion-figure host does: a
visible figure advances, a hidden one holds, damage lands on the figure node, and a
sibling painted later covers it like ordinary content.

## What is deliberately deferred

- TSX `FlowFigure` is implemented end to end (ADR-135): `<FlowFigure>` and its items lower to the
  additive `FlowFigure` / `FlowFigureItem` IR nodes with literal-only props (section 3.9 of
  [`ir-v1.md`](../specs/ir-v1.md)), codegen emits the builder calls into the generated base, and
  the compiled-runtime test compiles the generated header and drives it through a host. A Step
  `via` names a `FlowEdge` by its `id` prop and resolves to that edge's numeric id at codegen.
- Scale-to-fit is opt-in per host (`FlowFigureHost::set_fit` with
  `FlowFigureFit::Contain`): one uniform scale centres the intrinsic figure in the
  node box at paint time. There is still no layout-driven recompile; labels measured
  at build time simply scale with the figure.
- Curved edges exist as one cubic between the orthogonal portals (control points half
  the portal distance out along the exit/entry directions). Waypoint smoothing also
  exists: `route="smooth"` compiles three or more authored waypoints (the TSX
  `waypoints` string of `x,y` points) into a Catmull-Rom spline at build time, while one
  or two waypoints stay a polyline and zero falls back to the orthogonal portals.
  Arbitrary spline controls remain deferred. Automatic avoidance exists only as a
  one-step local heuristic for portal routes: when a third node's interior blocks the
  dominant-axis orthogonal route, the other axis' portals are tried once (kept only if
  clear); straight, curved and waypoint routes never reroute.
- Dashed strokes are painter-level: `dash_on`/`dash_off` runs are honoured by the same
  stamps (phase from the route start, shared by track and revealed prefix), so no sink
  dash operation is needed; per-edge phase offsets are not supported.
- Interaction: the host offers hit testing, click-to-seek, drag scrubbing and a hover
  ring (below); there is no hover-driven data readout.
- Access-node exposure: figure nodes are not exposed as separate accessibility-tree children.
  The snapshot builder walks real scene nodes, so per-node access nodes need new a11y
  infrastructure (virtual children) rather than more painter state; the host's `aria-live` /
  `aria-valuetext` announcements on the figure node are the interim surface.
- Per-step announcements landed with the host: `aria-live="polite"` is declared on the
  figure node at attach, and `aria-valuetext` names the occupied steps
  (`"<task>: <node>"`, `"A to B"` while travelling), rewritten only when a step key
  changes — tick advances, click and drag seeks all sync through the same path. The
  borrowed aria views are backed by an owning string in the entry (the
  `ChartAccessibilityBinding` discipline), and a full aria budget degrades silently
  rather than failing the figure. Cues are not announced.

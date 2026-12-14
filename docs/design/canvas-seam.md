# The Canvas seam (P18): foreign drawing surfaces inside the tree

Status: implemented (mode (a), then mode (b) issue #1720). Scope: the seam, not any one library — Rive (or any other
foreign 2D runtime) stays an application-level dependency the embedding app links, never a
bundled engine component ([performance-audit-2026-12.md](performance-audit-2026-12.md) P18).

## 1. The problem

Some pages need a region whose painting is owned by code Tessera does not control: a Rive
state machine animating a hero header, a game canvas, a custom plotting surface. Before this
seam there was no node whose paint could belong to an external runtime: `PaintSink` is
frame-global, `CustomElement` is a manifest-declared node type, and `draw_texture` exists only
as sink-level plumbing. An app that wanted a foreign surface had to fake it with an overlay
paint (wrong layer, no clip, no damage) or reimplement the foreign runtime's drawing.

The deliverable is the embedding contract: Tessera guarantees paint order, clipping to bounds,
and damage on dirty; the library owns its resource lifetime and its simulation clock.

## 2. Two modes

- **Mode (a) — sink commands (the default, shipped).** The library draws vector/text/image
  commands into the frame's `tessera::ui::paint::PaintSink`, command by command, in the
  node's own paint slot. A Rive CPU renderer emits its own path/texture command stream, which
  the host forwards into the sink; GPU upload stays Tessera's (the sink's, not the library's).
  The library never sees an RHI texture, a device, or a swapchain.
- **Mode (b) — library-owned texture (shipped, issue #1720).** The library owns a GPU texture
  (Rive's GPU renderers draw into a caller-provided surface) and Tessera composites it via
  `PaintSink::draw_texture` (the RHI sampled-target path) — one quad over the node's border
  box, in the same paint slot, behind the same surface/host pair. The shape mirrors mode (a):
  a derived `texture_frame(context)` override, else the `TextureFn` callback
  (`CanvasTextureFrame (*)(CanvasSurface&, const CanvasDrawContext&)` — the non-const
  borrowed-this receiver `on_pointer` uses, where `draw`'s sink argument makes the receiver
  redundant). The contract, shipped whole rather than half:

  - **Precedence:** a non-null texture composites **instead of** `draw` for that paint (a
    surface picks its mode for its lifetime, not per frame — both set means texture). A null
    texture means mode (a) or device loss, and `draw` runs as it always has, so a mode-(a)
    surface that never presents a texture is byte-identical to before mode (b).
  - **Resize feedback:** `texture_frame` is a *cheap getter* — the texels were rendered
    off-frame (`advance`, an event, a drained worker completion). The host calls
    `on_bounds_changed(context)` before `texture_frame` on the first paint and whenever the
    border box differs from the last painted box (never on a cache hit — the hook does not
    run there), so the owner learns its new size in paint and re-renders at it synchronously
    if it wants; otherwise the host stretches the old texture over the new box (filtering is
    the texture's own sampler) and the owner schedules the re-render off-frame plus
    `invalidate()`. Requesting a repaint from inside paint is a no-op by definition
    (`invalidate()` mid-paint), documented as such on both hooks.
  - **Device loss (owner-side, the chart precedent):** the host never touches device objects
    and offers no restore helper — canvas surfaces are already host-registered, and recreation
    is a device round-trip the library owns. After a loss the owner returns null (the host
    draws nothing for the slot; background only, the same no-op an empty mode-(a) draw is) or
    its new texture after recreating; `invalidate()` after recreation is what makes the
    composite resume.
  - **Lifetime (#1112 rule, same as charts):** the texture is borrowed; the paint cache
    records the pointer and replay samples the *current* texels. The owner keeps the texture
    alive until the next `invalidate()` after replacing it; replacing without `invalidate()`
    replays the old pointer (the documented hazard, pinned by test). Recreating the texture
    mid-paint is forbidden (the frame's pointer is already emitted; the next invalidate picks
    up the new one). A settled surface's replay never re-asks `texture_frame`.
  - **Units:** `context.bounds` is the border box in sink space (the same space `draw`
    receives); the host emits it as the quad rect unchanged and the *sink* scales to device
    pixels exactly as it does for every other command — no conversion lives in the seam, and
    `TextureDraw.rect`'s "device pixels" is that sink-space rect (ADR-083). Tint alpha folds
    `context.opacity` (node × host); RGB stays white.
  - **Sink support:** `PaintSink::supports_texture()` (default false — the CPU sink's
    documented no-op, since the CPU canvas has no RHI texture to sample) mirrors
    `supports_path()` (#1723); `Batched2DSink` answers true and the wrappers (clipped,
    recorder, LCD, text-shadow) delegate.

### Mode-(a) effect ceiling (issue #1723)

Mode (a) paints what the batched 2D sink can express from `PaintSink` commands: rects, rounded
rects, gradients, text, images, textures — and, since this slice, **one path draw**
(`PaintSink::draw_path`): filled and stroked polylines with either fill rule (non-zero /
even-odd), closed sub-paths, and stroke caps/joins, rasterized through the same path texture
cache as SVG vectors (GPU sink) or the CPU rasterizer (CPU sink). A contour is one draw, not
thousands of scanline rects. Apps opt in with `path_resources = true` on `WindowOptions` /
`CaptureOptions` / `WebAppOptions` when they ship no vector bundle (with one, the existing
vector stack serves paths too); without resources the draw is a counted no-op, and
`supports_path()` says so before the fact.

Mode (a) does **not** do per-pixel image effects: arbitrary blend of two textures beyond
source-over, hue rotation, thresholding and other shader-style filtering of a source image are
**mode-(b) / shader territory** (#1720, P20), not sink commands. An app that needs them owns a
texture and composites it (mode (b)); faking them with rects or tints in mode (a) is the
documented dead end this ceiling exists to prevent.

## 3. One route: in-pass paint

`canvas::CanvasHost` is a `paint::NodePaintHook`. Each registered surface draws in its node's
own paint slot — after the node's background and borders, inside its overflow clip, before its
children — and the emission is recorded into the per-node paint cache and the subtree draw
list like any other payload (`paint_pass.hpp`, issue #1112's chart route).

There is deliberately **no overlay route**. The chart host keeps one because its texture quad
predates the hook; a foreign surface is scene content, and an overlay paint (above later
siblings and overlays, damage-scissored by hand) would put it in the wrong layer with the
wrong clip. One route keeps z-order, clipping, caching and damage semantics single-sourced in
the paint pass. Register the host once:

- `FramePipeline::add_tick_host(&host)` (or `AppHost::add_tick_host`) for the per-frame advance;
- `FramePipeline::add_node_paint_hook(host)` (or the AppHost equivalent) for the paint slot.

## 4. The dirty contract: no change, no redraw

A surface that needs per-frame advancement (a Rive state machine) opts in with
`set_needs_tick(true)`. The host calls `advance(dt)` once per frame **before** `finish_frame`;
`advance` returns true while the surface still owes a later frame. The host marks the node
paint+render dirty **exactly** when `advance` returns true. A settled surface therefore
costs nothing — no advance calls it did not ask for, no dirty, no damage, no present — which
is the P3 held-fill rule ("a held frame must not re-dirty") applied to foreign content. The
engine must never force per-frame redraw of a settled surface: `tick` on a quiet host is a
no-op that allocates nothing and wakes nothing (`animating()` answers false, so the loop
idles on its pacer deadline).

Between frames, content changes the host cannot see are the owner's job, through the same
channel every hosted node uses: `CanvasSurface::invalidate()` marks the node paint+render
dirty (damage covers the box), and `detach()` dirties on the way out so the area repaints
without the surface. Because the paint pass records the emission, **any** change to what
`draw` would emit must be followed by one of those — a stale cache replay is the documented
failure mode of the hook itself, shared with charts.

`draw` must be a pure function of (`bounds`, `opacity`, `now_seconds`, the library's state):
the pass may skip it entirely on a cache hit. It must not mutate the scene (no attach/detach/
invalidate-other/layout calls mid-paint); `invalidate()` during paint is a defined no-op.

The simulation clock (`now_seconds`) is host-accumulated from `advance` deltas — monotonic,
paused time excluded — and is the same clock a deterministic test drives with a
`runtime::ManualClock`. Negative/NaN/infinite deltas advance nothing.

## 5. The `Canvas` intrinsic

`<Canvas>` is a leaf box (normative row:
[`elements-other.md`](../specs/jsx-intrinsics-v1/elements-other.md) section 1.1):

- **Layout** is ordinary style — `width`/`height`/`aspect-ratio`/`flex` are style properties,
  exactly like a `View`; there are no size props. Without a registered surface the box paints
  its own background/borders and nothing else, correctly sized and clipped.
- **Children: none.** Content comes from a registered `canvas::CanvasSurface`, never from
  JSX children; the leaf rule rejects them at lowering.
- **Events:** the full View event set (click, pointer down/up/move/enter/leave/cancel, wheel,
  long-press, context menu, keys, focus/blur, size-change, plus the animation events every
  node-bearing element takes). Input needs no new machinery: a `Canvas` is an ordinary scene
  node, hit testing and capture/bubble already deliver to it, and the surface owner subscribes
  like any behaviour (`onPointerMove={...}` in TSX, or a scene-event binding in C++).
- **Pointer forwarding** (issue #1704): the host installs PointerDown/PointerMove/PointerUp/
  PointerCancel bindings on the node's table at registration and forwards each delivery to the
  surface as a node-local `CanvasPointerEvent` (`on_pointer` virtual, else the `PointerFn`
  callback - the same precedence as draw). The table is shared with TSX-generated bindings under
  `kMaxEventBindings`, so a node that already binds four generated pointer handlers degrades:
  registration still succeeds (paint is the primary contract), never evicts a user binding, and
  `CanvasHost::pointer_input_installed` reports how many of the four landed. Detach removes
  exactly the installed contexts. `PointerCancel` is now a real scene event: the router
  dispatches it to the pointer's capture target before cleanup (section 7 of input.md).
- **Freehand input:** a stroke owner needs only `on_pointer` plus `draw_path`: on `Down` start a
  point list, on `Move` append (moves arrive outside the box under the router's implicit
  capture, in node-local coords that may be negative or past the edge - clamp), on `Up` commit,
  on `Cancel` discard. The input queue already coalesces moves per pointer
  ([`input_queue`](input.md) section 4), so delivered moves are the queue's survivors; an owner
  that wants every raw sample reads the queue, not this seam. Handler runs during input dispatch
  (outside paint): `invalidate()` is legal there; attach/detach mid-dispatch is the owner's hazard.
- **Accessibility:** implied role `img`. `label` is the accessible name (the `Path.label`
  rule: a string literal becomes `aria-label`; an explicit `aria-label` wins; a non-literal
  label is rejected at codegen). No label (or an empty one) means decorative: codegen emits
  `role="presentation"`, which drops the node from the accessibility tree — the
  `Image alt=""` rule. An explicit `role` replaces either arm.
- **Ref:** `Canvas` (the node's element kind is `Canvas`, interned as builtin 18, so
  `ref` targets and `face`-style reads keep working).

Codegen emits an ordinary scene node of element kind `Canvas` with no paint payload — the
paint belongs to the host. The app reaches the box by `id` (`register_surface_by_id`) or by
its `ref`, exactly like a chart host reaches a `Sparkline` box.

## 6. Lifetime rules

Both directions are borrowed, and both must be unwound in order:

1. Remove the host from every pipeline/AppHost hook list (`remove_tick_host`,
   `remove_node_paint_hook`) before destroying the host.
2. `detach()` every surface (or destroy the surface — `~CanvasSurface` detaches itself, and
   `~CanvasHost` detaches its surfaces). A node must never be destroyed while a surface is
   attached to it: the host's entry would dangle. Destroying the **surface** first is safe;
   destroying the **node** first is not — the same rule `ChartSurfaceHost` states for charts.
3. Then the node may leave the tree and die.

A surface attaches to exactly one host and one node. Registration may allocate (the entry
vector); the steady state — tick a settled surface, replay a clean node from cache —
allocates nothing.

## 7. Why Rive stays app-level

Rive is MIT-licensed and linkable, but bundling it would make Tessera own a foreign runtime's
release cadence, texture-path bugs and state-machine semantics forever, for every user who
never embeds one. The audit's acceptance is "one external runtime linked unmodified in mode
(a)" — the app links Rive, forwards its CPU command stream through a `CanvasSurface`
subclass (~30 lines), and Tessera's part (slot, clip, damage, clock) is this seam. Nothing in
the seam names a foreign API: mode (a) speaks only `PaintSink`.

## 8. What this slice does not do

- **Mode (b) texture effects beyond compositing** (shader-style filtering, blending two
  textures, hue rotation): shipped as the composite contract in section 2; the effects
  themselves stay library-side shader territory, as section 2's mode-(a) ceiling states.
- **A gallery acceptance fixture** (the landonorris.com-shaped page with bit-identical static
  goldens and one live foreign surface): the seam is proven by unit tests and the codegen
  runtime test (a generated `<Canvas>` box painted through the hook); the fixture page itself
  is the follow-up landing, with the app-side Rive link.
- **`animation-timeline: scroll()`** (P19, subset) shipped against the root scroller (see
  animation-runtime.md section 18); `view()` cover timelines shipped in slice 3, named/`animation-range` later.
- No per-surface *layout* sizing callbacks: style sizes the box. (Pointer forwarding shipped
  with issue #1704; see section 5. `on_bounds_changed` is paint-time size *feedback* for
  mode (b), not a layout input — the box is already styled when it fires.)

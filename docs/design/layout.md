# Layout: the formatting-context engine

Status: implementation started for Big Step B2 (runtime slice; see
[AGENTS.md Big Steps](../../AGENTS.md#big-steps-group-work-dont-micro-step)). The engine is the
formatting-context layer of [ADR-143](../../decisions/ADR-143-layout-formatting-contexts.md): flex,
block, grid, table, leaf and hidden contexts behind one dispatcher, with grid lanes still to come
(slice 9). There is no third-party layout library in the build. The design rationale and the exact
rules each context reproduces are in [`layout-contexts.md`](layout-contexts.md); this document is
the map of the subsystem.

The public seam is `include/tessera/ui/layout/layout_engine.hpp` +
`src/ui/layout/layout_engine.cpp`. It maps a computed-style tree to a parallel `LayoutInput` tree and
returns fractional absolute boxes in DFS order. Internally `ctx::ContextEngine`
(`src/ui/layout/context/`) syncs that tree into a retained `ctx::LayoutTree`, runs the dispatcher
from the root, and walks the laid-out nodes into a `LayoutResult`.

Non-empty leaf `text` is measured through `ui/text/text_measure.hpp`, backed by a bounded
`TextMeasureCache` (capacity configurable per engine); the default `StubTextMeasurer` is
deterministic, and a host that paints real glyphs installs `FontTextMeasurer`
(`ui/text/font_text_measurer.hpp`) instead so the box is sized from the same FreeType metrics and
HarfBuzz advances the renderer draws with - mixing the stub layout with real glyphs makes an
auto-width box disagree with its ink by a string-dependent amount (issue #314).

`apply_layout` maps the absolute boxes back onto scene `Node`s as parent-relative bounds, leaving
unchanged boxes clean and marking changed ones paint/render dirty. `LayoutScheduler`
(`ui/layout/layout_scheduler.hpp`) caches the last result and reuses it only while the layout-input
signature (`ui/layout/layout_signature.hpp`, section 8.1) is unchanged, so clean frames and spurious
layout dirt (paint-only style changes) reuse boxes while any real input change reflows. Independent
subtrees (overlays/popups) can be relaid out in isolation with `LayoutEngine::layout_subtree` +
`LayoutScheduler::relayout_subtree`, which patches the cached boxes while preserving the subtree
root's parent offset; structural removals inside the subtree still require `invalidate()` or a full
update. A subtree run uses a fresh engine, so it does not disturb the retained tree's shape.

`add_scene_damage` consumes a `DirtyPass` result, filters `Paint`/`Render` nodes, snaps their world
bounds with `pixel_snap`, and feeds the damage accumulator. `DamageTracker` retains the previous
world bounds per node (bounded LRU), damages both old and new rects when a node moves, and prunes
ids no longer present in the scene.

The deterministic corpus, snapshots and work baselines that pin this engine's output are in
[`layout-parity-corpus.md`](layout-parity-corpus.md). Terms (`ComputedStyle`, golden, scene graph)
are in [`glossary.md`](../reference/glossary.md). Style inputs come from the stylesheet engine
([`stylesheet-v1.md`](../specs/stylesheet-v1.md)).

## 1. Goals

- CSS Flexbox implemented natively; no hand-written layout path is hidden behind a dependency.
- A small CSS Grid subset implemented as a formatting context (issue #249). The normative value list
  is [`grid-v1.md`](../specs/grid-v1.md).
- HTML tables as a context, with the rules of [`table-layout.md`](table-layout.md).
- Intrinsic text measurement through the text stack.
- Fractional layout internally; deterministic integer-pixel paint alignment.
- Incremental layout from dirty flags; no full-tree relayout for local changes.

Non-goals in V1 (first release; scope rule in
[AGENTS.md Non-negotiables](../../AGENTS.md#non-negotiables) item 8): subgrid, masonry, dense
auto-placement, full CSS tables, browser quirks. Grid lanes is a V1 follow-up (ADR-143 section 7).

## 2. Pipeline

```text
ComputedStyle (layout longhands)
  -> ResolvedStyle per node (style_resolve.cpp)
  -> LayoutInput tree (public, scene-shaped)
  -> ContextEngine::sync  -> ctx::LayoutTree / LayoutNode
  -> compute_child_layout(root, ContextInput)     the dispatcher
       -> one context per node: flex, block, grid, table, leaf, hidden
       -> per-node NodeLayoutCache answers repeated (node, input) pairs
       -> absolute children resolved once, after the context returns
  -> box walk (pre-order, table rows before cells)
  -> LayoutResult (x, y, width, height) per node
  -> paint-time pixel snap
  -> scene bounds updated -> paint dirty
```

The scene graph owns node identity; the layout tree is a parallel structure keyed by the same ids.
It is retained across frames and updated on structural changes, so a clean subtree is not rebuilt.

## 3. Formatting contexts

Everything below `LayoutEngine` is internal to `src/ui/layout/context/` (ADR-143 section 3). A context
answers one question: given a node, its style and a `ContextInput` (known dimensions, available space
and a run mode), return a `ContextOutput` (border-box size, content size and optional first
baseline). A context lays out only its in-flow children, and only through the dispatcher.

| Context | What it owns |
|---|---|
| `FlexContext` | direction, wrap, grow/shrink/basis, justify, align, gap, `order`, min/max, aspect ratio, baseline alignment, auto margins, `display: contents` children |
| `BlockContext` | `display: block`: a child fills its container unless sized, no margin collapsing, no floats; shares the flex core where behavior matches |
| `GridContext` | track parsing and sizing, placement, spans, named lines/areas, auto-flow and gap; item sizes through the dispatcher |
| `TableContext` | captions, anonymous boxes, row groups, `colspan`/`rowspan`, collapsed borders; cells sized through the dispatcher |
| `LeafContext` | text, images and measured elements: text measurement, first baseline and the text-fit fact |
| `HiddenContext` | `display: none`: a zero box at the parent origin, descendants zero |

`compute_child_layout` (`context/dispatcher.cpp`) is the only way any node is laid out. It returns
the hidden result for `display: none`, looks the `(node, input)` pair up in the node's
`NodeLayoutCache`, selects the context from the node's `ContextKind` (decided when the style is
resolved), stores the result, and - in `PerformLayout` mode only - resolves absolutely positioned
children.

### 3.1 The per-node cache

`NodeLayoutCache` holds one `PerformLayout` result and a small set of `ComputeSize` results keyed on
`(known.w, known.h, avail.w kind+value, avail.h kind+value)`. A full layout also answers a measure
query with the same key; a measure never answers a full-layout query. A known dimension makes that
axis's available space irrelevant and is normalized out of the key. Sixteen measure slots match the
budget the old engine kept; the overflow block is allocated lazily, so an ordinary leaf or container
never pays for it. The cache is invalidated by the same events that mark layout dirty (section 8).

### 3.2 Absolute positioning

`position: absolute` and `fixed` children are out of flow for every context. After the context
returns, the dispatcher resolves each one against its containing block, the padding box of the
nearest positioned ancestor (the root's is the viewport), by calling `compute_child_layout` with the
inset-derived known dimensions. This replaces the old grid rule that placed absolute children as
items (ADR-143 delta D2, recorded on the corpus).

Flex items have the automatic minimum size of CSS Flexbox 1 section 4.5, so content overflows its
container instead of being overlapped or broken:

* **Column** (`context/flex_context.cpp`): an item whose size comes from its content (`height` and
  `flex-basis` auto, `overflow: visible`, `min-height` unset) does not shrink below that content.
  Not yet applied to items with a declared `height` or `flex-basis`.
* A percentage `flex-basis` (the `0%` of `flex: 1`) in a column resolves only against a definite
  height. Under an automatic or `min-height` one the item is as tall as its content, and then takes
  its share of any free space. A height the column's content produced is not definite
  (`ContextInput::content_height`), also for a block's child.
* **Row** (`context/flex_minimum.cpp`, `context/min_content.cpp`): an item with `overflow: visible`
  and `min-width` unset is not narrower than its min-content width (the longest word, summed or
  maximised through the subtree), capped by its own `width` and `max-width`. It applies to shrinking,
  growing and `flex-wrap` line breaking. `overflow-wrap: anywhere` and `word-break: break-all` or
  `break-word` lower it to one character; `overflow-wrap: break-word` does not, as in browsers.

`min-width: 0` (`min-height: 0`) or any other `overflow` opts out. Two differences from browsers in
the min-content walk: a clipping box (`overflow` other than `visible`) contributes only its padding
and border to its ancestors, where a browser counts its content, and a grid or table counts only its
widest child.

### 3.3 Grid

The supported values are the compatibility matrix in
[`stylesheet-v1.md`](../specs/stylesheet-v1.md) section 11 and, normatively,
[`grid-v1.md`](../specs/grid-v1.md). In short: fixed/percentage/`fr`/`auto`/`min-content`/
`max-content` tracks, `minmax()`, `fit-content()`, `repeat(<integer>, ...)`,
`grid-auto-columns`/`grid-auto-rows`, named lines, `grid-template-areas`/`grid-area`, item lines and
`span`, `gap`, `justify-items`/`justify-self`, `align-items`/`align-self`,
`justify-content`/`align-content`, and `grid-auto-flow: row | column [dense]`.

A grid item is dispatched twice: once with the min-content/max-content available space to size a
content track, and once with the resolved area to place it. Both calls go through the cache, so the
measure a placement pass needs is the measure the sizing pass already ran. Nesting therefore works
without an independent root per item: a grid inside a grid is a normal child.

Consequences worth knowing:

- The container's `order` does not apply to grid items; `order` only sorts them for auto-placement,
  as in CSS.
- Content-sized tracks do not shrink below the item's min-content size. Prefer `fr` tracks for
  wrappable text.
- An inner grid's contribution to an outer content-sized track is its own content size; give the
  inner grid an explicit size (or keep the outer tracks fixed/`fr`) when it must not be measured.

Not supported: subgrid, masonry, dense auto-placement for named areas, the `grid`/`grid-template`/
`grid-area` shorthands beyond the documented subset, and `baseline` alignment (accepted and treated
as `start`).

### 3.4 Tables

`TableContext` keeps the model and rules of [`table-layout.md`](table-layout.md): caption boxes
outside the table box, anonymous groups for loose rows, `colspan`/`rowspan`, and collapsed borders.
The box walk emits rows before cells, which the committed corpus records.

### 3.5 Positioning

- `static`/`relative`: normal flow + offset, handled by the context.
- `absolute`: out of flow, resolved once by the dispatcher (section 3.2).
- `fixed`: viewport-relative (the window/scroll-container policy is not specified in this doc).
- `sticky`: implemented in the scroll/layout pass; scroll-container semantics are in
  [`scroll-and-gestures-v1.md`](../specs/scroll-and-gestures-v1.md).

## 4. Style resolution

`style_resolve.cpp` maps a `ComputedStyle` to one `ResolvedStyle` per node, including the
`display`/context-kind decision and the `display: contents` forwarding rules (ADR-136: flex factors
and margins declared on a host travel to the first real box below it). It reproduces the old
engine's arithmetic so the corpus stays byte-equal:

- Percentages are resolved against the containing block; a cyclic percentage behaves as `auto`.
- `box-sizing` is normalized before resolution: the default is `content-box` (the CSS default, set in
  [`stylesheet-v1.md`](../specs/stylesheet-v1.md) section 11); `content-box` and `border-box` are both
  supported.
- Undefined lengths are represented as NaN; min/max skip an undefined side, and a defined max equal
  to min wins.
- Defaults are the old engine's: no shrinking unless the cascade says otherwise, `flex-basis: auto`,
  and a root page that resolves like the document element.

## 5. Measurement

```cpp
struct MeasureConstraints {
    float available_width;
    float available_height;
    MeasureMode width_mode;   // undefined, exactly, at_most
    MeasureMode height_mode;
};

struct MeasureResult {
    float width;
    float height;
    float baseline;           // optional
};

using MeasureText = std::function<MeasureResult(
    std::string_view text, const TextStyle&, const MeasureConstraints&)>;
```

Rules:

- The text stack owns shaping/line breaking; layout never rasterizes glyphs.
- Measurement is cached by `(text, style, constraints)`; invalidated by text/font/style change.
- A looser or equal earlier measurement answers a tighter one, as the old engine's measure cache did;
  the leaf context keeps that rule deliberately (the corpus pins the boxes it produces).
- Images use intrinsic size/aspect ratio; missing assets use a deterministic placeholder.
- Baseline alignment uses the text baseline, not the box bottom.

### 5.1 The measure/paint contract

Layout and paint must measure with one font source. For a content-sized text leaf with a border and
horizontal padding, layout keeps the fractional measured size and paint snaps the edges
(section 6), so the invariant is

```text
box width  == measured advance + 2 * border + 2 * padding     (before the paint snap)
box width  >= painted ink span
```

The second half matters because a glyph's side bearing can exceed its advance; the padding absorbs
that overhang, which is what keeps a centred label off the border. `StubTextMeasurer` cannot satisfy
the first half - its advance is a fixed `0.5 * font_size` per code point - so a host that paints real
glyphs installs `FontTextMeasurer` (`ui/text/font_text_measurer.hpp`) instead. Breaking this rule is
issue #314: the box was 1px short for one label and 2px wide for another because the stub and the
glyph renderer disagreed per string. Pinned by `tests/unit/text_measure_paint_tests.cpp`.

## 6. Pixel alignment

Layout keeps fractional geometry. At paint time, snap **edges**, not sizes, to avoid gaps. The
contract is implemented by `include/tessera/ui/layout/pixel_snap.hpp` (`round_half_up`,
`snap_scalar`, `snap_rect`):

```text
scale = max(dpi_scale, 1.0)
left   = round_half_up(x * scale) / scale
right  = round_half_up((x + width) * scale) / scale
top    = round_half_up(y * scale) / scale
bottom = round_half_up((y + height) * scale) / scale
paint_width  = right - left
paint_height = bottom - top
```

`round_half_up(v) = floor(v + 0.5)` for non-negative coordinates; negative coordinates use
`ceil(v - 0.5)` to keep symmetry. Golden mode (deterministic reference-image tests,
[`golden-tests-v1.md`](../specs/golden-tests-v1.md)) uses `scale = 1.0` and the same rule.

The rounding rule is a compatibility contract: changing it requires a golden update and a
documented note.

## 7. Direction and writing mode

- `direction: ltr/rtl` selects the resolved direction; RTL flips start/end edges, not explicit
  left/right.
- The logical inline-axis longhands (`margin-inline-*`, `padding-inline-*`, `inset-inline-*`,
  `border-inline-*`) resolve against each node's own direction
  ([`stylesheet-v1.md`](../specs/stylesheet-v1.md) section 11.1).
- Text bidi/shaping is the text stack's job; layout receives measured runs.
- Vertical writing modes are parsed but layout is LTR/RTL-first in V1.

## 8. Dirty and incremental layout

- Structural change (child add/remove/reorder) -> mark parent layout dirty.
- Layout-affecting style change (size, flex, padding, margin, position, gap, font, text) ->
  mark node layout dirty.
- Window/DPI/safe-area/orientation change -> mark root layout dirty.
- Text/font change -> invalidate measurement cache and mark layout dirty.
- Layout result change -> update scene bounds and mark paint/render dirty.
- Subtree-affecting changes (`display:none`, visibility, transform/clip) follow
  [`dirty-rendering.md`](dirty-rendering.md).

The layout tree is retained; nodes are not rebuilt every frame. Invalidating a node clears its cache
and marks an ancestor `child-dirty` until it reaches one already marked. Ancestors are not cleared,
because an ancestor re-runs only when the size a dirty child reports to it changes (the size-stable
keep, [`layout-contexts.md`](layout-contexts.md) sections 2.2 and 4.2). A clean subtree can be skipped
by its recorded box count.

### 8.1 Layout-input signature

`layout_signature(root, viewport)` (`ui/layout/layout_signature.hpp`) folds the complete layout
input into one deterministic FNV-1a 64-bit value in a single allocation-free pass over the
`LayoutInput` tree. `LayoutScheduler::update` computes it every call and reuses the cached
`LayoutResult` when it matches the value stored with that result, then counts a `cache_hits()`
entry and does not run the engine. A mismatch reflows, stores the new signature and counts
`layout_runs()`. `needs_layout` is only a hint: a caller may report layout dirt conservatively, but
a reported dirt whose inputs are unchanged is spurious and is safe to drop.

Included in the signature:

- **Tree shape**: node id, child count and child order, recursively. Node ids are included because
  a box belongs to an id, so a re-keyed identical geometry is still a different result.
- **Layout longhands**, exactly the computed properties style resolution reads: `display`,
  `flex-direction`, `flex-wrap`, `justify-content`, `align-items`, `align-content`, `align-self`,
  `position`, `overflow-x`/`-y`, `direction`, `box-sizing`, `width`/`height`/`min-*`/`max-*`,
  `flex-basis`/`-grow`/`-shrink`, `aspect-ratio`, `margin-*`, `padding-*`,
  `border-*-width`/`border-*-style`, `top`/`right`/`bottom`/`left`, `row-gap`/`column-gap`, and
  `field-sizing` (it decides whether an empty leaf is a measured node).
- **Text measurement longhands**, exactly what `text_style_from` reads: `font-size`,
  `line-height`, `letter-spacing`, `font-weight`, `font-style`, `white-space`.
- **Measured text**: the node's `text` bytes. A text change can change a measured leaf even when
  the surrounding box has fixed dimensions, so it always invalidates; the guard does not try to
  prove text changes geometry-neutral.
- **Viewport**: `width`, `height`, `dpi_scale` (each as a 32-bit bit pattern).

Deliberately excluded: paint-only and interaction longhands, which cannot move a box — all colors,
backgrounds, borders' `*-color`/`border-radius`, `box-shadow`, `opacity`, `visibility`,
`transform`, `z-index`, `text-overflow` (documented paint-only in `text_measure.hpp`), and any
custom property (`font-family` is a layout longhand: it picks the measured face). `ComputedStyle` is a sorted map, so declaration insertion order does not affect
the signature, and only present layout properties are folded in: removing a property whose value
equalled the engine default still triggers a (safe, redundant) reflow.

Guarantee: two inputs with the same signature produce the same boxes, because the signature covers
everything style resolution and the measure callback consume, and both are pure functions of those
inputs. A hit is therefore equivalent to a reflow for the same signature; the only gap is the
64-bit hash collision probability. The equivalence test
(`tests/unit/layout_signature_tests.cpp`) asserts the guarded boxes field-for-field against a fresh
engine layout for paint-only, text-only, width, reorder, viewport and invalidate scripts, and
asserts zero reflows for paint-only dirt and exactly one for each real change.

Hit rate in the `AppHost` path: a paint-only inline-style edit
(`Node::set_inline_style("background", ...)`) rebuilt the selector tree and still missed the guard.
The signature was right and the input really did differ. `AppHost::apply_root_size` passed a
temporary string to `set_inline_style` for the host-owned root `width`/`height`, while
`Node::set_inline_style` *borrows* its name/value (the caller keeps the storage alive, as generated
code does with literals). The temporary was freed at the end of the constructor expression, so the
computed root values were read from freed bytes; once a rebuild reused that heap block, the input
became `width: "320px"` -> `width: <freed bytes>` and the guard correctly reported a changed input.
The rule: a borrowed inline-style value must outlive the declaration it is stored in. `AppHost` now
writes the root size as typed pixels (ADR-085 slices 7a/7c), which own no text or buffer, so a
rebuild produces the same typed input and the paint-only edit is a hit.
The cascade never re-serializes unrelated longhands: a value that reaches `ComputedStyle` is a
copied `std::string`, and the guard hashes only the properties in the include lists above, so a
re-resolved default cannot masquerade as a layout change.

`invalidate()` clears both the result and the signature. A successful `relayout_subtree` also drops
the signature: the patch is a subtree snapshot resolved against the subtree root's own width and
siblings are left untouched, which is an approximation of a full reflow. The next `update`
therefore reflows, bounding the patch to the case it was designed for (an independent
overlay/popup) instead of letting a later hit stand for the approximation.

## 9. Performance

- Target: 10k nodes with a shallow tree in a single-digit millisecond budget on desktop (reference
  hardware is not specified).
- Avoid allocations in steady state; the store is a pooled `LayoutNode` arena and the per-pass
  scratch is reused.
- One per-node cache answers both measure and layout queries; sixteen measure slots keep a wide
  container from re-measuring every row (ADR-143 section 13.1).
- No string comparisons in the hot path; use property ids/enums.
- Profile layout separately from style/paint; record the per-context counters
  (`LayoutComputed`, `LayoutMeasured`, `LayoutCacheHit`, `LayoutDispatched`) in the diagnostics
  overlay ([`diagnostics.md`](diagnostics.md)).

## 10. Tests

- Box corpus: width/height/min/max, padding/margin/border, percentages, aspect ratio.
- Flex corpus: direction, wrap, grow/shrink/basis, justify/align, gap, absolute children.
- Grid corpus: fixed/repeat/`fr`/`auto` tracks, span, gap, alignment, RTL, auto-flow, nesting with
  flex ([`grid-v1.md`](../specs/grid-v1.md); `grid_layout`).
- Table corpus: captions, spans, loose rows, collapsed borders (`table_layout` and siblings).
- Text measure: intrinsic size, wrapping, baseline, ellipsis.
- RTL: start/end mapping, mirrored layout.
- Rounding: edges at 1.0/1.25/1.5/2.0 scale; no gaps/overlaps.
- Incremental: dirty-only layout equals full relayout for the same inputs.
- Parity: the committed corpus in `tests/golden/layout/` through `layout_parity` and
  `layout_context_*_parity`.
- Golden: fixed viewport/DPI/fonts; byte-identical layout dumps.

## 11. Open questions

- Grid lanes: the fourth context, spelled `display: grid-lanes`; design in ADR-143 section 7.
- Browser-divergence policy for `box-sizing` (the default is `content-box`; any difference from
  browsers is not yet listed).
- Sticky positioning and scroll-container semantics (see
  [`scroll-and-gestures-v1.md`](../specs/scroll-and-gestures-v1.md)).
- Container queries and their interaction with layout invalidation (see
  [`responsive.md`](responsive.md)). Proposed answer, with component size observation and a layout
  read model: [`layout-observation.md`](layout-observation.md) (ADR-041, Proposed).
- Baseline alignment for mixed fonts/emoji.

# CSS Grid subset (V1)

Status: implemented for Big Step B2 (issue #249). This is the normative value list for the grid
subset that [`stylesheet-v1.md`](stylesheet-v1.md) section 11 (compatibility matrix, **Grid** row)
names. Rationale, the engine seam and the nesting story are in
[`layout.md`](../design/layout.md); the per-property consumer record is in
[`stylesheet-property-status-v1.md`](stylesheet-property-status-v1.md).

The engine is a C++ `GridEngine` under `src/ui/layout/` behind the layout seam
(`ui/layout/layout_engine.hpp`). UI code never includes it: `LayoutEngine` is the only caller.
There is no new dependency (no taffy, no Rust toolchain).

## 1. Properties and supported values

| Property | Supported values | Initial |
|---|---|---|
| `display` | `grid`, `inline-grid` (both block-level in V1: there is no inline formatting context) | `inline` |
| `grid-template-columns`, `grid-template-rows` | `none`; a whitespace-separated track list of `<length>`, `<percentage>`, `<flex>` (`<number>fr`), `auto`, `min-content`, `max-content`, `minmax(<min>, <max>)`, `fit-content(<length-percentage>)` `repeat(<integer>, <track-list>)` and `repeat(auto-fill | auto-fit, <track-list>)` (section 3.4), each optionally preceded or followed by `[line names]` | `none` |
| `grid-auto-columns`, `grid-auto-rows` | one or more track sizes (the same forms as above, without `repeat()`, line names or `none`); the list cycles over the implicit tracks | `auto` |
| `grid-template-areas` | `none`, or one quoted string per row of space-separated area names and `.` null cells | `none` |
| `grid-column`, `grid-row` | `auto`, `<integer>` (1-based line, negative counts back from the explicit grid's last line), `<name>`, `<integer> <name>`, `span <integer>`, `span <name>`, `span <integer> <name>`, and the two-value form `<grid-line> / <grid-line>` (when both sides are spans, the end one is dropped) | `auto` |
| `grid-template` (shorthand) | `none`, `<rows> / <columns>`, or `[ <line-names>? <string> <track-size>? <line-names>? ]+ [ / <columns> ]?` | (shorthand) |
| `grid-area` (shorthand) | one to four `<grid-line>` values separated by `/`, expanded to `grid-row` and `grid-column` | (shorthand) |
| `grid-auto-flow` | `row`, `column`, `dense`, `row dense`, `column dense` | `row` |
| `justify-items`, `align-items` | `start`, `end`, `center`, `stretch`, `normal`, `left`, `right`, `flex-start`, `flex-end`, `legacy`, `baseline` (`baseline` behaves as `start` for a grid item) | `legacy` / `stretch` |
| `justify-self`, `align-self` | the same set plus `auto` (inherits the container's items value) | `auto` |
| `justify-content`, `align-content` | `start`, `end`, `center`, `stretch`, `normal`, `flex-start`, `flex-end`, `left`, `right`, `space-between`, `space-around`, `space-evenly` | `normal` |
| `row-gap`, `column-gap`, `gap` | `<length>` (the stylesheet engine's unit set: `px`, `rem`/`em`, `vw`, `vh`, `pt`) or `<percentage>`; `normal` means no gap. `gap` is the `row-gap`/`column-gap` pair shorthand. | `normal` |

`grid-column` and `grid-row` are registered as **longhands** that carry the whole `<start> / <end>`
value. V1 has no `grid-column-start`/`grid-column-end`/`grid-row-start`/`grid-row-end` longhands and
no `grid` shorthand. `grid-template` expands to the rows, columns and areas longhands: `none`,
`<rows> / <columns>`, or the row-string form (`"a b" 40px "c b" / 1fr 2fr`, a string with no size
being an `auto` row). The other shorthand, `grid-area`, splits its
`/`-separated value into `grid-row` and `grid-column` (an omitted side copies the matching start when
that is a name and is `auto` otherwise, as in CSS).

An item with `aspect-ratio` and an auto block size takes it from its used inline size, as in Chromium: it is not stretched on that axis (an explicit `align-self: stretch` keeps the stretch), taller content wins, and `min-`/`max-` sizes still bound it. An auto inline size next to a definite block size follows the ratio unless `justify-self` is `stretch`.

`minmax()` is supported with a non-flexible minimum: `minmax(<length-percentage> | min-content |
max-content | auto, <length-percentage> | <flex> | min-content | max-content | auto)`. A `<flex>`
minimum (`minmax(1fr, 2fr)`) is invalid, as in CSS.

A value outside this grammar is **never silent**: the declaration validator drops it and reports
`UnsupportedValue` with a message that names the unsupported forms, and `@supports` answers `false`
for it. The same parser serves the validator, `@supports` and the layout engine
(`ui/style/layout/grid_values.hpp`), so the three cannot disagree.

## 2. Track sizing

The algorithm is a documented subset of CSS Grid section 12:

1. Fixed and percentage tracks resolve immediately (a percentage resolves against the container's
   content box on that axis; a percentage in an indefinite container behaves as `auto`).
2. Content-sized tracks (`auto`, `min-content`, `max-content`, and the implicit tracks that
   auto-placement creates) take the largest max-content contribution of the items in them. An item
   spanning several tracks distributes the deficit it adds equally across the tracks it spans.
   A `min-content` track is sized to the item's min-content width: a text leaf measured at zero
   width reports its longest unbreakable run, and a container (without a definite width) is laid
   out at zero width and reports how far its descendants reach, plus its right inset, capped by
   its max-content width. A `container-type: inline-size` item contributes zero, yet is stretched
   to its area when placed. Once the columns are known, a stretched item's height is measured
   again at its column width, so an auto row is as tall as the text wrapped at that width.
   `fit-content(<limit>)` is `minmax(auto, max-content)` with the growth limit capped at the limit,
   but never below the min-content base: `fit-content(60px)` over 88px of text and a 40px longest
   word is 60px, and `fit-content(10%)` of a 300px container is 40px, not 30px. A percentage limit
   in an indefinite container is no limit. `fit-content()` tracks do not stretch like `auto` tracks.
3. Free space then grows the non-flexible tracks up to their growth limits (`minmax()` maxima).
4. Remaining free space is shared by the `fr` tracks in proportion to their flex factors. If the
   free space is negative, an `fr` track keeps its base size and the grid overflows.
5. When the leftover space is still positive and `align-content`/`justify-content` resolves to
   `normal`/`stretch` (the CSS default), the `auto` tracks stretch equally to fill the container.
   Otherwise the track grid is aligned in the container by `align-content`/`justify-content`.

Gaps are subtracted before `fr` distribution and counted between spanned tracks.

## 3. Placement

Items are placed in `order`-modified document order (the same stable `order` sort the flex adapter
uses), then:

1. An item with both axes definite is placed at its lines.
2. In a `row` flow an item with a definite row and an auto column fills the first free column of that
   row; in a `column` flow an item with a definite column fills the first free row of that column.
   These are placed before any cursor placement, as in CSS Grid 1, section 8.5.
3. The remaining items, in document order, are placed by a sparse cursor in the `grid-auto-flow`
   direction (`row`: fill a row, then the next row; `column`: fill a column, then the next column).
   An item with a definite line on the flow's own axis (a `row` flow with `grid-column: 1 / 3`) moves
   the cursor to that line, starting the next row when the line is before the cursor, and takes the
   first row where it fits; it does **not** jump ahead of the items before it in the document. The
   cursor never moves backwards in `sparse` packing. With `dense` the cursor restarts at the first
   cell before every auto-placed item, so an item takes the first hole it fits in, which can put it
   ahead of items before it in the document (CSS Grid 1, section 8.5, step 4).
4. Implicit tracks created outside the explicit template are sized by `grid-auto-columns`/
   `grid-auto-rows`, cycling the list from the first implicit track, and are `auto` when it is not set.

### 3.1 Named lines

A `[name ...]` group in a template names the line it sits on; adjacent groups merge, and a name after
the last track names the final line. Inside `repeat()` the names repeat with the tracks, and the line
between two repetitions carries both the trailing and the leading names. A name is a CSS identifier
(not `span`, `auto`, `none` or a CSS-wide keyword) and is case-sensitive.

`grid-column: <name>` places on the first line of that name, `<integer> <name>` on the nth (a negative
integer counts from the last), and `span <name>` or `span <integer> <name>` extends to the nth line of
that name after the start (or before the end when only the end is definite). When there are fewer
named lines than asked for, every implicit line past the explicit grid is assumed to carry the name,
so the item lands in the implicit grid; a negative count that runs out clamps to line 1. A named span
on an item with no definite line counts as `span 1`.

A lone name names both sides (`grid-column: sidebar` is `sidebar / sidebar`). A name with an integer
leaves the other side `auto`.

### 3.2 Areas

`grid-template-areas` makes a rectangular grid of area names. Every row must have the same number of
cells and every name must fill one rectangle, or the whole value is invalid (reported by the validator,
false in `@supports`, no areas at layout). The area grid is part of the explicit grid: tracks past the
template list are implicit and sized by `grid-auto-*`, and negative line numbers count from the
larger of the two.

Each area `foo` adds the implicit lines `foo-start` and `foo-end` on both axes. A name written
without an integer that matches no line name falls back to the area's line: `grid-column: foo` is
`foo-start / foo-end`, and `foo` as a start is `foo-start`, as an end `foo-end`. An explicit line
named `foo` wins over the area. `grid-area: foo` is `grid-row: foo / foo; grid-column: foo / foo`.

An item whose lines resolve below 1 is clamped to the first track. A `span` or line number over
100000 is invalid at parse time; a valid but oversized value is clamped at layout to the implicit
grid (section 3.3), so a hostile span can neither loop nor allocate unbounded memory.

### 3.3 Hostile-input limits

The grid runs on the UI thread on untrusted stylesheet data, so its placement is bounded on every
axis. These limits are normative; a value outside them is clamped, never a hang, an unbounded
allocation or an out-of-bounds write.

- **Explicit tracks:** a template or `grid-auto-*` list holds at most 1000 tracks, including a
  `repeat()` expansion; a value past it is invalid.
- **Implicit tracks:** the implicit grid is capped at **1000 tracks per axis**. An item placed past
  the cap is pinned to the last in-grid track, so the track-sizing arrays stay bounded.
- **Spans:** `grid-column`/`grid-row` line numbers and `span` values parse up to 100000. At layout
  a span is clamped to the track count: an auto-placed item's span is capped at the explicit/implicit
  grid (CSS Grid 1, 8.5: an auto-placed item does not extend the grid), and a pinned item's span is
  capped at the 1000-track implicit-grid limit. A hostile `grid-column: 1 / span 100000` therefore
  covers the whole grid, not 10^10 cells.
- **Occupancy grid:** the placement cursor's occupancy bitmap is sized from the capped track counts,
  and its grow step refuses a `rows * columns` product that would overflow `size_t`. The cursor
  loop's exit condition does not depend on the span being satisfiable: a span larger than the track
  count breaks out and pins the item, so it cannot loop forever.

The regression net is `tests/unit/grid_limits_tests.cpp` (a `span 5` over three columns, a
`span 100000` square, a pinned `1 / span 100000`, and the direct cursor pass).

### 3.4 Auto-repeat

`repeat(auto-fill, <track-list>)` and `repeat(auto-fit, <track-list>)` (issue #1305) take the number
of repetitions from the container, not from the value. At most one auto-repeat may appear in a
list, beside any other tracks and line names; the names written before it name its first line and
the names after it the line after its last. A track of the pattern needs a size known without
content: a fixed or percentage minimum or maximum (`minmax(100px, 1fr)` qualifies, `1fr` and `auto`
do not), and line names inside the pattern are invalid, as is a second auto-repeat.

The count is the largest integer for which the tracks fit (CSS Grid 2 section 7.2.3.2): each track
counts at its maximum when that is definite, else at its minimum (a track with neither counts as
zero), the gaps between all tracks are included, and a percentage resolves against the container.
It is at least 1, so a container narrower than one track still gets a column. When the container
size on that axis is not definite the count is 1. The total, with the other tracks, is capped at
the 1000-track limit (section 3.3).

`auto-fit` then collapses the repetitions no item starts in or spans, after placement: the track
and its gap are removed (its line names move to the next line), so the used tracks stretch into the
space (`repeat(auto-fit, minmax(100px, 1fr))` over two items in 350px gives two 175px columns,
where `auto-fill` keeps three 116.67px tracks). The regression net is
`tests/unit/grid_auto_repeat_tests.cpp`.

## 4. Alignment

`justify-items`/`align-items` on the container supply the default, and `justify-self`/`align-self`
on the item override it (`auto` inherits). `stretch` fills the grid area; `start`/`end`/`center`
size the item to its max-content size, clamped to the area, and position it there. `left`/`right`
are physical; `start`/`end` mirror with `direction: rtl`. Margins are subtracted from the area, and
the border box is positioned inside what remains.

## 5. Direction

`direction: rtl` mirrors the column order: track 1 starts at the container's right edge, and the
logical `start`/`end` alignment values swap. `writing-mode` is not a layout input: V1 is
horizontal-only (see [`text.md`](../design/text.md)).

## 6. Nesting and the layout seam

A grid container is a formatting context: its items are sized and placed through
`compute_child_layout`, so a grid inside a flex container is measured and sized like any other flex
item. A flex container inside a grid, text measurement and the text measure cache all work through
the same dispatcher. Grid inside grid works by the same path: the inner grid is a child measured and
placed through the dispatcher, so its contribution to an outer content-sized track is measured from
its own content size; give the inner grid an explicit size (or keep the outer tracks fixed/`fr`)
when it must not be measured.

## 7. Out of scope for V1

Subgrid (not standardised or implementable on the current track model without a nested track sizing
pass), `fit-content()` inside `minmax()`, the
`grid`/`grid-template` shorthands, the `grid-column-start`-style longhands, implicit tracks before
the first explicit line (a negative named count clamps to line 1), and `baseline` alignment
(accepted and treated as `start`). `minmax()` with a flexible minimum is
invalid. Absolutely positioned children of a grid container are taken out of flow by the dispatcher
(ADR-143 delta D2): they occupy no cell (corpus case `absolute_child_D2`).

## 8. Performance

A 1,000-item grid (`repeat(10, 1fr)` columns, 100 fixed rows) lays out in **15 ms** (measured range
14–24 ms over five runs on the reference machine of the #241 CPU benchmark,
[`cpu_benchmark.txt`](../../tests/golden/perf/cpu_benchmark.txt)), far inside that benchmark's
4500 ms first style+layout budget for 12 000 nodes. The measured number is printed by `grid_layout`
(`ctest -R grid_layout -V`). A grid with fixed or `fr` tracks performs one old engine layout per item;
content-sized tracks add one max-content measure per item.

# Table layout

How the `table` family of HTML tags lays out ([ADR-079](../../decisions/ADR-079-html-table-layout-engine.md),
ADR-059 group D, issue #543). The tag table is normative in
[`html-aliases.md`](../specs/jsx-intrinsics-v1/html-aliases.md); the property rows are in
[`stylesheet-property-status-v1.md`](../specs/stylesheet-property-status-v1.md). Read
[`layout.md`](layout.md) and [`grid-v1.md`](../specs/grid-v1.md) first: the table engine sits on the
same seam as the grid engine.

## 1. Shape of the solution

A table is a carrier, not a node kind. `table`, `thead`, `tbody`, `tfoot`, `tr`, `td`, `th`,
`caption`, `colgroup` and `col` all lower to `View`; what makes them a table is the computed
`display` the user-agent sheet gives each tag (`table`, `table-header-group`, `table-row-group`,
`table-footer-group`, `table-row`, `table-cell`, `table-caption`, `table-column-group`,
`table-column`). An author can write the same values on any `View`.

```text
View[display: table]          measured leaf in the old engine, like a grid
  measure callback  ->  TableEngine over the whole LayoutInput subtree
    TableEngine  ->  GridItemLayouter (flex engine) lays out each cell subtree
```

The `table` node is also CSS's *table wrapper box*: its the old engine box spans the captions, and the box
reported for the node is the table box between them (section 5). `is_grid_container` is true for a table, so the cold tree and the retained tree both treat it as a
measured leaf with an owned subtree input, and the signature of the whole subtree decides reuse. The
engine lives in `src/ui/layout/table_*.cpp`: `table_model.cpp` (structure), `table_columns.cpp` (column
widths), `table_layout.cpp` (rows, positions, boxes).

ADR-143 slice 6 ports the same model and arithmetic onto the formatting-context layer
(`src/ui/layout/context/table_*.cpp`; [`layout-contexts.md`](layout-contexts.md) section 8.3): every
cell and caption is laid out through `compute_child_layout` instead of a fresh old-engine root, and
`anonymous_table.*` stays a pre-pass. The old engine path above was the production one until slice 7
swapped the engine and slice 8 removed it; the context's boxes match this note's corpus case by case.

## 2. Structure

The model is built in one pass over the children of the table, classified by `display`:

| Child | Becomes |
|---|---|
| `table-caption` | a caption, above (`caption-side: top`) or below the grid |
| `table-column-group`, `table-column` | column specifications (width, `span`); no box and no space |
| `table-header-group`, `table-row-group`, `table-footer-group` | a row group holding its rows |
| `table-row` directly under the table | a row of the anonymous group shared by consecutive loose rows |
| `table-cell`, or anything else | a cell of an anonymous one-row (CSS 17.2.1 for the cases the tags can produce) |
| `display: none` | nothing; its subtree reports zero boxes at the origin |

Inside a row every non-hidden child is a cell, whatever its `display`. The first header group is
placed before every body and the first footer group after, wherever they sit in the source.

**Spans.** `td`/`th` `colSpan` and `rowSpan` and `col`/`colgroup` `span` lower to `aria-colspan` and
`aria-rowspan` (the ARIA names of the same facts), which the two builders of a layout tree copy into
`LayoutInput::col_span`/`row_span` (`apply_table_spans`; the app host and the preview use the same
function) and the layout signature hashes. A bad value is 1; a `rowspan` of 0 reaches the end of the
row group.

**Placement** is CSS 2.1 17.5.2.1: a cell takes the first free column of its row; a `rowspan` marks
its slot in the rows below, never past the end of its group; a cell pushed by a span above starts at
the next free column. The column count is the widest row or the number of `col` specifications.

## 3. Column and row sizing

Each cell is measured through the grid layouter: max-content is a layout with no constraint, and
min-content is the grid's own helper (`item_min_content_width`: a text leaf at zero width, a container
by how far its descendants reach). A cell with an authored fixed `width` is its own min and max.

**Auto layout** (the default):

1. A column's min and max are the largest of its single-column cells; an authored px width (a cell or
   a `col`) makes the column fixed, a percentage width makes it a percentage column.
2. A spanning cell that is wider than its columns widens them in proportion to their current size
   (equally when none has any), narrow spans first; columns with an authored width only grow when
   all of them have one.
3. The table width `W`: a definite width is `max(width, sum of mins)`; otherwise the table shrinks to
   fit: `min(max-content, max(min-content, available))`, where `available` is the old engine's at-most probe.
   A caption's min-content also raises the minimum.
4. Fixed and percentage columns take their width (a percentage of `W`, at least the min). The auto
   columns share the rest: all at min when there is no room, between min and max in proportion when
   there is some, and beyond max in proportion to max when there is more. With no auto column the
   surplus is spread over the others.

**Fixed layout** (`table-layout: fixed` with a definite width): widths come from `col`, then the cells
of the first row, never from content; columns without a width share what is left equally.

**Rows.** Each cell is laid out again at its final width (so text wraps at its column) with the
`fill` flag, giving its height. A row is as tall as its tallest single-row cell or its own `height`;
a spanning cell that is taller than its rows widens them in proportion. A definite table height
spreads its extra over the rows in proportion. The final cell layout is exact on both axes: a cell
always fills its slot over its own `width`/`height`.

**Spacing.** In the separate model `border-spacing` (one or two px lengths) sits between cells and
between the cells and the table edge. In the collapse model there is none.

**Vertical alignment.** A `table-cell` is a column box; `vertical-align: middle`/`bottom` maps to its
`justify-content` (centre, end), and `top` to start. The user-agent sheet sets `middle` on
the groups and rows and cells inherit it, as in Chrome.

**Baseline alignment** (CSS 2.1 17.5.3). A single-row cell with `vertical-align: baseline` reports the
baseline of its first text leaf (`GridItemLayout::baseline`, measured by the layouter). The baseline
cells of a row share the lowest of those baselines: each moves its content down by the gap to it
(the cell box keeps its slot) and the row grows by the largest shift. A cell with no text, or one
that spans rows, stays top-aligned.

## 4. Collapsed borders

With `border-collapse: collapse`, cells draw their own borders, so two adjacent cells would show two
lines. The engine overlaps them: at every column and row boundary the facing borders are shared by
the narrower one's width, so the wider border is what shows, and at the table edge a cell overlaps
the table's own border the same way. The overlap per boundary is taken from the widest border of the
cells on each side, which is exact for the usual uniform border. Table width and height subtract the
overlaps; spans see the same gap.

**Painting.** A collapsed table and its cells do not paint their own borders
(`collapses_borders`, `src/ui/paint/paint_table_borders.cpp`). After its children the table gathers
the four edge strips of itself and of every cell (from the scene: bounds, borders, `display`), resolves
conflicts as CSS 2.1 17.6.2.1 does, and paints the survivors: the wider border wins, then the style
(double, solid, dashed, dotted, ridge, outset, groove, inset), then a cell over the table, then the
earlier cell. A strip another one covers entirely is not painted, and the rest are painted weakest
first, so a partial overlap shows the winner. The table is never recorded in the per-node paint cache
(its lines come after its children, like a mask) and the retained draw list holds them as ops.

**Hidden, rows and corners** (#1073). A `border-style: hidden` edge is a segment with no width that
beats every other border and paints nothing; it covers whatever it spans along its line, so it
removes the whole boundary (the other side's border included). Rows and row groups take part
with their own boxes, in the CSS source order: cell, row, row group, table (a wider row border wins
over a cell border, an equal one loses to the cell). A vertical strip runs the full height of its box,
so at a join of unequal widths the corner belongs to the wider border (strips are painted weakest
first).

**Row and group borders push cells** (#1093). Layout resolves a cell's border on each table-facing
edge against the row's and row group's (top of the first row, bottom of the last, left and right at
the outer columns): when they are wider than the cell's own, the cell box is inset by the difference
(`Cell::push`, `push_cells_from_row_borders` in `table_columns.cpp`) inside its slot, the slot grows
by it, and the overlap model sees the wider border. The row's strip then paints in the band the cell
left, and the cell's own border falls under it.

**Column and column-group borders** (#1093). In the collapse model a `col` and a `colgroup` get the
column's box (the grid's height; a group spans its columns, zero boxes in the separate model), so
paint resolves their borders after the cell, row and row-group ranks (source order: cell, row, row group,
column, column group, table) and they never paint their own. Layout pushes cells like a row border does:
a column's left/right border on the cell's outer physical column, a group's on its outermost columns, top
(first row) and bottom (last row) on every column it covers (`ColumnSpec::border`, `column_border_for`).

## 5. Captions, boxes and direction

**Wrapper box.** A caption is a child of the table wrapper box, outside the table box's border and
padding (CSS 17.4). The table is one old-engine leaf whose box is the wrapper: its margins, width and place in
the parent's flow are the table's, its border and padding sit around the grid, and the captions sit
above and below the bordered part. The engine lays a caption at the border-box width, at
`-padding-top - border-top` above the content origin (top) or after the bottom inset (bottom); the
table node's `LayoutBox` is then shrunk by the caption heights (`shrink_to_table_box`, in the cold and
the retained box walk), so the node's bounds are the bordered table while its caption children lie
outside them. A percentage padding resolves against the containing block's width (CSS 2.1 8.4), for
the top and bottom sides too. The measure callback is not handed the parent's size, but the old engine has
already resolved the table's own percentage padding against it, so the callback recovers that width
from a percentage side and hands it to the engine as `GridContentBox::containing_width`; the caption
then spans the padded border box. An authored point
`height` is the table box's (CSS 17.4) and the captions come on top of it: `apply_style` leaves such a
table's the old engine height auto (`table_declared_content_height`), and the measure callback runs the engine with
`GridContentBox::height_excludes_captions`, so the rows fill `height + captions` and the old engine sizes the wrapper
to the result. A percentage `height` resolves the same way through a second layout pass: the old engine resolves
the percentage against the containing block's height and hands the measure callback the table box's
content height as an exact constraint; the callback returns that height plus the captions, and
`set_table_wrapper_height` pins the wrapper to it as a point height (through `box-sizing`) so the
captions sit outside the table box (`rerun_percent_height_tables` in the retained tree, which then
restores the percentage style so a containing-block change re-resolves; the cold tree records the same
height per grid context). In `box-sizing: border-box` the resolved percentage padding comes out of an
authored point height too (`table_declared_content_height` takes the containing width).

**Anonymous table wrapper** (CSS 17.2.1). In a block container (`display: block`, `flow-root`,
`inline-block`, `list-item`) each run of consecutive `table-*` children is wrapped in an anonymous
`table`. The wrapper is layout-only: `wrap_stray_table_parts` copies the `LayoutInput` tree with the
wrappers inserted (ids carry bit 63 on top of the first wrapped child's id, so the retained tree
keeps one node per wrapper) before `LayoutEngine::layout` and `layout_subtree` hand it to the
retained, cold and scheduled paths, and `drop_anonymous_boxes` removes the wrapper's box from the
result, so there is one box per scene node in tree order. The copy is made only when the tree has a
stray part. A flex or grid container blockifies its items instead and does not wrap.

The engine emits one box per node id: captions and cells with their subtrees, a box for each row and
row group, and zero boxes for hidden subtrees (and for `col`/`colgroup` outside the collapse model). `direction: rtl` mirrors the
columns.

A table in a block parent is shrink-to-fit through the user-agent sheet's inline marker
(`align-self: -tessera-inline`); the anonymous wrapper carries the same marker.

## 6. Accessibility

The aliases inject `role="table"`, `"row"`, `"cell"`, `"columnheader"` and, on `thead`/`tbody`/`tfoot`,
`"rowgroup"` (`caption`, `colgroup`, `col` carry none). `Role` gains `Table`, `Row`, `Cell`,
`ColumnHeader`, `RowHeader` and `RowGroup`:

| Role | AT-SPI | UIA | Android class |
|---|---|---|---|
| `table` | table | Table | `TableLayout` |
| `row` | filler | Group | `TableRow` |
| `cell` | table cell | DataItem | `TextView` |
| `columnheader` | table column header | HeaderItem | `TextView` |
| `rowheader` | table row header | HeaderItem | `TextView` |
| `rowgroup` | filler | Group | `TableRow` |

The snapshot lists the nodes in tree order with their laid-out rectangles. `aria-colspan`/
`aria-rowspan` stay on the scene node, and the builder also writes a `TablePosition` on the snapshot
node: the row and column counts on a `Table`, and on each cell its 0-based row, column and spans,
placed by the rule of section 2 (first free column, a rowspan reserves the rows below up to the end of
its row group; `src/ui/accessibility/a11y_table.cpp`). A cell outside any table is not a table cell. A row header is `<th scope="row">` or
`role="rowheader"`: `scope="row"` injects the role unless the author wrote one, `col`, `colgroup`,
`rowgroup` and `auto` keep the column header, and any other value is `TESSERA_JSX_SUBSET_HTML_ATTR`.
The AT-SPI role numbers are those of `atspi-constants.h`. Both bridges answer from the same
`a11y_table.hpp` queries: AT-SPI exposes `Table` (counts, cell lookup, indices, extents, headers) and
`TableCell` (position, spans, table, header cells); UIA exposes `Grid`/`Table` on the table and
`GridItem`/`TableItem` on a cell. Table selection is not modelled (selection queries answer empty).

## 7. Tests

| Test | Covers |
|---|---|
| `table_layout` | hand-computed corpus: auto sizing, spacing, colspan, rowspan, `rowspan=0`, header/footer order, captions (inside the border box and outside it), percentage padding in the caption width, the anonymous wrapper on the retained and cold paths, definite and percentage widths, `col`, fixed layout, collapse, RTL, vertical-align, anonymous rows, hidden nodes, nested tables, span signature |
| `table_height` | point and percentage table heights excluding captions (content-box and border-box), updated through the retained update path, and border-box percentage padding in the height (#1093) |
| `table_gap` | baseline alignment of cells (#1049) |
| `table_row_border` | a row, `col` or `colgroup` border wider than its cells' borders pushes them in; column boxes (#1093) |
| `table_collapsed_border_paint` | the resolved lines: the wider border shows, a cell beats the table edge, separate borders unchanged, `hidden` removes a boundary, a row border takes part |
| `lowering_inline_span` | `th scope` values and the rejection of an unknown one |
| `ua_stylesheet`, `schema`, `schema_golden` | the tag defaults, alias rows, role tokens, typings |
| `a11y_table`, `a11y_atspi_mapping`, `a11y_uia_mapping` | roles in the snapshot and the platform maps |
| gallery `tables_light`/`tables_dark` | lavapipe goldens of a real page (a data table, spans, a collapsed table, a fixed table, a caption, baseline alignment, a bordered table with its caption outside, a row border with a hidden cell border and row headers, stray cells in an anonymous table) |

## 8. Not done

Baseline alignment, the `rowheader`/`rowgroup` roles and the AT-SPI role numbers landed with #1049; the
wrapper box (caption outside the border, anonymous table) and the collapsed-border resolution landed
with #1066; `border-style: hidden`, row and row-group borders, the corner join and `th scope` landed
with #1073 and #1049; the AT-SPI/UIA table interfaces landed with #1092. The table `height` that
excludes the captions (point and percentage heights), row/group borders pushing cells, column and
column-group borders (section 4), percentage padding in the caption width, and border-box percentage
padding in the height (section 5) landed with #1093. Nothing tracked in #1093 remains open.

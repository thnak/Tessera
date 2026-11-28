## Table height excludes captions (#1093, first slice)

An authored point `height` on a table is now the table box's (CSS 17.4); captions come on top.

- `apply_style` leaves such a table's Yoga height auto (`table_declared_content_height`, border-box aware).
- The grid measure callback runs the engine with `GridContentBox::height_excludes_captions`, so the rows fill `height + captions` and Yoga sizes the wrapper from the result. The placed pass is unchanged (it gets the wrapper height).
- Test `height_excludes_captions` (content-box and border-box, top and bottom captions).
- docs/design/table-layout.md sections 5 and 8 document the seam for the rest: percentage height, percentage padding in the caption width (measure context needs the parent's available width), column/column-group border lines handed to paint, row/group border pushing cells.

Verification: GCC 15 -Werror table_layout/gap/collapsed/layout tests and gallery table goldens (lavapipe) pass on thnak-server; Windows vs2026 table_layout passes; gates 15/15.

Refs #1093, #1073, #1049.

🤖 Generated with [Claude Code](https://claude.com/claude-code)

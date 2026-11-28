## Issue #1049 table gaps, slice 1

Based on the farm-23 branch (PR #1058, the table engine), which is not on main yet: merge #1058 first.

### What changed
- **Baseline alignment**: `vertical-align: baseline` on a single-row cell reports its first text baseline (`GridItemLayout::baseline`); the baseline cells of a row share the lowest one, their content moves down and the row grows (CSS 2.1 17.5.3).
- **Roles**: `rowheader` and `rowgroup` (`Role::RowHeader`/`RowGroup`; AT-SPI table row header / filler, UIA HeaderItem / Group, Android TextView / TableRow). `thead`/`tbody`/`tfoot` inject `role="rowgroup"`; a row header is `role="rowheader"`. Schema goldens regenerated.
- **AT-SPI role numbers** checked against `atspi-constants.h`: the whole `AtspiRole` table was off by one (StatusBar collided with TableCell, Paragraph with Application). Now Table 55, TableCell 56, TableColumnHeader 57, TableRowHeader 58, PushButton 43, Entry 79, etc.
- Gallery tables page gains a baseline row; `tables_light`/`tables_dark` regenerated on lavapipe.

### Verification
- Linux (GCC 15, box thnak-server): table_layout, table_gap (new), a11y_table, a11y_atspi_mapping, a11y_atspi_bridge, a11y_uia_mapping, schema, schema_golden pass; gallery goldens regenerated and re-verified with lavapipe.
- `python -B scripts/gates.py --quiet`: 15/15. clang-format 22.1.3 on every changed C++ file.
- Not run on Windows (no local build in this worktree).

### What is left
- #1049 narrowed to: per-edge collapsed-border resolution and single painting (needs a table-level paint pass after the cells), `th scope`, AT-SPI/UIA table interfaces.
- #1066 (new): wrapper box for caption outside the border and the anonymous table wrapper.

Refs #1049, #543, #1066

// SPDX-License-Identifier: MIT

// `DataGridCell`, one body cell of a `DataGridRow` (DataGridRow.tsx,
// docs/specs/components/DataGrid.md). Any content in the Children slot. `width` is the column
// width in px and must equal the `width` of the column's `DataGridHeadCell` (0 = share the free
// width equally); `align` is `"start"`, `"center"` or `"end"` (numbers end). A `cell`; not
// focusable (the row is). Parts: `tdg-cell`, `tdg-align-<align>`, from `datagrid.css`.

import { Children } from "tessera";

export type DataGridCellProps = { width?: int; align?: string; children: Children };

export function DataGridCell({ width = 0, align = "start", children }: DataGridCellProps) {
  return (
    <View
      role="cell"
      className={`tdg-cell ${width > 0 ? "tdg-fixed" : "tdg-flex"} tdg-align-${align}`}
      style={{ width: width > 0 ? `${width}px` : "auto" }}
    >
      {children}
    </View>
  );
}

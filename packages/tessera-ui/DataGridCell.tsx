// SPDX-License-Identifier: MIT

// `DataGridCell`, one body cell of a `DataGridRow` (DataGridRow.tsx,
// docs/specs/components/DataGrid.md). Any content in the Children slot. `width` is the column
// width in px and must equal the `width` of the column's `DataGridHeadCell` (0 = share the free
// width equally); `align` is `"start"`, `"center"` or `"end"` (numbers end). A `gridcell`.
//
// `pin` is `"none"`, `"start"` or `"end"` (the column's pinned zone, from `ColumnLayout`): it draws the
// zone edge, and inside a `DataGridScroll` the cell stays in view, `pinOffset` px from that edge (the
// summed widths of the pinned columns outside it, `data_grid::pin_offset`); `colIndex` is the 1-based `aria-colindex` (0 = not stated; set it when columns
// are reordered or pinned). For a cell that is a stop of a cell-navigation grid use `DataGridNavCell`
// (`tabIndex` is a compile-time literal, so focus is a separate component). Parts: `tdg-cell`,
// `tdg-align-<align>`, `tdg-pin-start`, `tdg-pin-end`, from `datagrid.css`.

import { Children } from "tessera";

export type DataGridCellProps = {
  width?: int;
  align?: string;
  pin?: string;
  pinOffset?: int;
  colIndex?: int;
  children: Children;
};

export function DataGridCell({
  width = 0,
  align = "start",
  pin = "none",
  pinOffset = 0,
  colIndex = 0,
  children,
}: DataGridCellProps) {
  return (
    <View
      role="gridcell"
      aria-colindex={colIndex}
      className={`tdg-cell ${width > 0 ? "tdg-fixed" : "tdg-flex"} tdg-align-${align} tdg-pin-${pin}`}
      style={{
        width: width > 0 ? `${width}px` : "auto",
        left: pin === "start" ? `${pinOffset}px` : "auto",
        right: pin === "end" ? `${pinOffset}px` : "auto",
      }}
    >
      {children}
    </View>
  );
}

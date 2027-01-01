// SPDX-License-Identifier: MIT

// `DataGridNavCell`, a body cell that is one stop of a cell-navigation grid (ADR-109,
// docs/specs/components/DataGrid.md): a `DataGridCell` with `tabIndex={0}` inside a
// `focusGroup="grid"` body, so the arrows move between cells in two dimensions. Enter or F2 calls
// `onActivate` (an editable column starts editing there). `label` names the cell for assistive
// technology (the text it holds, plus the column when that helps). `width`, `align`, `pin` and
// `colIndex` are as on `DataGridCell`. Parts: `tdg-cell`, `tdg-cell-nav`, `tdg-align-<align>`,
// `tdg-pin-start`, `tdg-pin-end`, from `datagrid.css`.

import { Children, KeyEvent } from "tessera";

export type DataGridNavCellProps = {
  width?: int;
  align?: string;
  pin?: string;
  pinOffset?: int;
  colIndex?: int;
  label?: string;
  onActivate?: () => void;
  children: Children;
};

export function DataGridNavCell({
  width = 0,
  align = "start",
  pin = "none",
  pinOffset = 0,
  colIndex = 0,
  label = "",
  onActivate,
  children,
}: DataGridNavCellProps) {
  return (
    <View
      role="gridcell"
      tabIndex={0}
      aria-label={label}
      aria-colindex={colIndex}
      className={`tdg-cell tdg-cell-nav ${width > 0 ? "tdg-fixed" : "tdg-flex"} tdg-align-${align} tdg-pin-${pin}`}
      style={{
        width: width > 0 ? `${width}px` : "auto",
        left: pin === "start" ? `${pinOffset}px` : "auto",
        right: pin === "end" ? `${pinOffset}px` : "auto",
      }}
      onKeyDown={(e: KeyEvent) => {
        (e.key === "Enter" || e.key === "F2") && onActivate();
      }}
    >
      {children}
    </View>
  );
}

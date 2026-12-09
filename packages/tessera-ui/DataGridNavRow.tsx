// SPDX-License-Identifier: MIT

// `DataGridNavRow`, one body row of a cell-navigation grid (ADR-109,
// docs/specs/components/DataGrid.md): a `row` that takes no focus, because its cells
// (`DataGridNavCell`) are the stops of the `focusGroup="grid"` body. `rowId`, `index`, `label`,
// `selected` and `onSelect` are as on `DataGridRow`; `selectable` adds a leading check cell that is
// itself a stop (Space or Enter toggles it, `onSelect(rowId)`). Parts: `tdg-row`, `tdg-row-on`,
// `tdg-checkcell`, `tdg-cell-nav`, `tdg-check`, from `datagrid.css`.

import { Children, KeyEvent } from "tessera";

export type DataGridNavRowProps = {
  rowId: int;
  index: int;
  label?: string;
  selectable?: boolean;
  selected?: boolean;
  onSelect?: (id: int) => void;
  children: Children;
};

export function DataGridNavRow({
  rowId,
  index,
  label = "",
  selectable = false,
  selected = false,
  onSelect,
  children,
}: DataGridNavRowProps) {
  return (
    <View
      role="row"
      aria-label={label}
      aria-rowindex={index + 2}
      aria-selected={selected}
      className={`tdg-row tdg-body-row ${selected ? "tdg-row-on" : "tdg-row-off"}`}
    >
      {selectable && (
        <View
          role="gridcell"
          tabIndex={0}
          aria-label={`Select ${label}`}
          className="tdg-checkcell tdg-cell-nav"
          onClick={() => onSelect(rowId)}
          onKeyDown={(e: KeyEvent) => {
            (e.key === " " || e.key === "Enter") && onSelect(rowId);
          }}
        >
          <View className={`tdg-check ${selected ? "tdg-check-on" : "tdg-check-off"}`}>
            <Text aria-hidden={true}>{selected ? "✓" : ""}</Text>
          </View>
        </View>
      )}
      {children}
    </View>
  );
}

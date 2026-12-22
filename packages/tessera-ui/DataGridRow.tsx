// SPDX-License-Identifier: MIT

// `DataGridRow`, one body row of a `DataGrid` (DataGrid.tsx, docs/specs/components/DataGrid.md).
// The cells are the Children slot (the cell template: `DataGridCell`s holding any content). `rowId`
// is the row's stable key (an `int`, passed back to `onSelect` and `onActivate`, so a selection
// survives a sort or a page change) and `index` its 0-based position in the whole result (for
// `aria-rowindex`, header = 1). The row is one roving-focus stop of its body
// (`focusGroup="vertical"` on the rowgroup: Up and Down move, Home and End jump); a grid whose
// cells are the stops uses `DataGridNavRow` instead. `selectable` shows a leading check box; click or
// Space calls `onSelect(rowId)`, Enter calls `onActivate(rowId)`, only while the row itself holds
// focus (a key in a cell's own control stays there); `selected` marks the row
// (`aria-selected`, the raised look). A caller that puts rows in a `VirtualList` wraps this in its own
// row component with scalar props (an item template takes a component instance, #1219). Parts:
// `tdg-row`, `tdg-row-on`, `tdg-checkcell`, `tdg-check`, from `datagrid.css`.

import { Children, KeyEvent } from "tessera";

export type DataGridRowProps = {
  rowId: int;
  index: int;
  label?: string;
  selectable?: boolean;
  selected?: boolean;
  onSelect?: (id: int) => void;
  onActivate?: (id: int) => void;
  children: Children;
};

export function DataGridRow({
  rowId,
  index,
  label = "",
  selectable = false,
  selected = false,
  onSelect,
  onActivate,
  children,
}: DataGridRowProps) {
  return (
    <View
      role="row"
      tabIndex={0}
      aria-label={label}
      aria-rowindex={index + 2}
      aria-selected={selected}
      className={`tdg-row tdg-body-row ${selected ? "tdg-row-on" : "tdg-row-off"}`}
      onClick={() => selectable && onSelect(rowId)}
      onKeyDown={(e: KeyEvent) => {
        if (e.target === e.currentTarget) {
          e.key === " " && selectable && onSelect(rowId);
          e.key === "Enter" && onActivate(rowId);
        }
      }}
    >
      {selectable && (
        <View role="gridcell" aria-hidden={true} className="tdg-checkcell">
          <View className={`tdg-check ${selected ? "tdg-check-on" : "tdg-check-off"}`}>
            <Text aria-hidden={true}>{selected ? "✓" : ""}</Text>
          </View>
        </View>
      )}
      {children}
    </View>
  );
}

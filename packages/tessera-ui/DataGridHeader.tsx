// SPDX-License-Identifier: MIT

// `DataGridHeader`, the header row of a `DataGrid` (DataGrid.tsx, docs/specs/components/DataGrid.md).
// The Children slot holds the `DataGridHeadCell`s. When `selectable` is true a leading check cell
// is the select-all control: a `checkbox` named by `selectAllLabel` whose `aria-checked` is
// `"true"`, `"mixed"` or `"false"` from `selected` (`"all"`, `"some"`, `"none"`, the caller counts) and that
// calls `onSelectAll` on click, Enter and Space (the engine's button-like keyboard click). The row
// itself is not focusable. Parts: `tdg-row`, `tdg-head`, `tdg-checkcell`, `tdg-check`, from `datagrid.css`.

import { Children } from "tessera";

export type DataGridHeaderProps = {
  selectable?: boolean;
  selected?: string;
  selectAllLabel?: string;
  onSelectAll?: () => void;
  children: Children;
};

export function DataGridHeader({
  selectable = false,
  selected = "none",
  selectAllLabel = "Select all rows",
  onSelectAll,
  children,
}: DataGridHeaderProps) {
  return (
    <View role="row" aria-rowindex={1} className="tdg-row tdg-head">
      {selectable && (
        <View role="columnheader" aria-label={selectAllLabel} className="tdg-checkcell">
          <View
            role="checkbox"
            tabIndex={0}
            aria-label={selectAllLabel}
            aria-checked={selected === "all" ? "true" : selected === "some" ? "mixed" : "false"}
            className={`tdg-check ${selected === "none" ? "tdg-check-off" : "tdg-check-on"}`}
            onClick={() => onSelectAll()}
          >
            <Text aria-hidden={true}>
              {selected === "all" ? "✓" : selected === "some" ? "–" : ""}
            </Text>
          </View>
        </View>
      )}
      {children}
    </View>
  );
}

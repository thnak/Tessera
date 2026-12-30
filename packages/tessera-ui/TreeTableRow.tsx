// SPDX-License-Identifier: MIT

// `TreeTableRow`, a branch row of a `TreeTable` (docs/specs/components/TreeTable.md). The first
// column is drawn here: indent by `level` (1 to 6), a twisty and `name`, `nameWidth` px wide (0 =
// share the free width; it must equal the first `DataGridHeadCell`). The other cells are the
// Children slot (`DataGridCell`s). Expansion is controlled: `expanded` in, `onToggle(rowId)` out.
//
// Keys, only while the row itself has focus: Right expands a closed row, Left collapses an open one
// (the other way round in a right-to-left page),
// Space calls `onSelect`, Enter calls `onActivate`; Up, Down, Home and End come from the body's
// vertical focus group. Click selects; a click on the twisty toggles without selecting.
// Parts: `tdg-row`, `tdtt-name`, `tdtt-twisty`, `tdtt-level-<1..6>`.

import { Children, ClickEvent, KeyEvent } from "tessera";
import { DataGridCell } from "./DataGridCell";

export type TreeTableRowProps = {
  rowId: int;
  index: int;
  name: string;
  level?: int;
  nameWidth?: int;
  selected?: boolean;
  expanded?: boolean;
  expandLabel?: string;
  collapseLabel?: string;
  onToggle?: (id: int) => void;
  onSelect?: (id: int) => void;
  onActivate?: (id: int) => void;
  children: Children;
};

export function TreeTableRow({
  rowId,
  index,
  name,
  level = 1,
  nameWidth = 0,
  selected = false,
  expanded = false,
  expandLabel = "Expand",
  collapseLabel = "Collapse",
  onToggle,
  onSelect,
  onActivate,
  children,
}: TreeTableRowProps) {
  const depth = clamp(level, 1, 6);
  return (
    <View
      role="row"
      tabIndex={0}
      aria-label={name}
      aria-rowindex={index + 2}
      aria-level={`${depth}`}
      aria-expanded={expanded}
      aria-selected={selected}
      className={`tdg-row tdg-body-row ${selected ? "tdg-row-on" : "tdg-row-off"}`}
      onClick={() => onSelect(rowId)}
      onKeyDown={(e: KeyEvent) => {
        if (e.target === e.currentTarget) {
          e.key === " " && onSelect(rowId);
          e.key === "Enter" && onActivate(rowId);
          (e.rtl ? e.key === "ArrowLeft" : e.key === "ArrowRight") && !expanded && onToggle(rowId);
          (e.rtl ? e.key === "ArrowRight" : e.key === "ArrowLeft") && expanded && onToggle(rowId);
        }
      }}
    >
      <DataGridCell width={nameWidth}>
        <View className={`tdtt-name tdtt-level-${depth}`}>
          <View
            role="button"
            aria-label={`${expanded ? collapseLabel : expandLabel} ${name}`}
            className="tdtt-twisty"
            onClick={(e: ClickEvent) => {
              e.stopPropagation();
              onToggle(rowId);
            }}
          >
            <Text aria-hidden={true}>{expanded ? "-" : "+"}</Text>
          </View>
          <Text className="tdtt-label">{name}</Text>
        </View>
      </DataGridCell>
      {children}
    </View>
  );
}

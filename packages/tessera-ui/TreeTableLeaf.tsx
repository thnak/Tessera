// SPDX-License-Identifier: MIT

// `TreeTableLeaf`, a row of a `TreeTable` with no children (docs/specs/components/TreeTable.md).
// It is a separate component from `TreeTableRow` because a leaf must not report `aria-expanded`
// (the `TreeItem`/`TreeLeaf` split). The props are those of `TreeTableRow` without the expansion
// ones. Parts: `tdg-row`, `tdtt-name`, `tdtt-spacer`, `tdtt-level-<1..6>`.

import { Children, KeyEvent } from "tessera";
import { DataGridCell } from "./DataGridCell";

export type TreeTableLeafProps = {
  rowId: int;
  index: int;
  name: string;
  level?: int;
  nameWidth?: int;
  selected?: boolean;
  onSelect?: (id: int) => void;
  onActivate?: (id: int) => void;
  children: Children;
};

export function TreeTableLeaf({
  rowId,
  index,
  name,
  level = 1,
  nameWidth = 0,
  selected = false,
  onSelect,
  onActivate,
  children,
}: TreeTableLeafProps) {
  const depth = clamp(level, 1, 6);
  return (
    <View
      role="row"
      tabIndex={0}
      aria-label={name}
      aria-rowindex={index + 2}
      aria-level={`${depth}`}
      aria-selected={selected}
      className={`tdg-row tdg-body-row ${selected ? "tdg-row-on" : "tdg-row-off"}`}
      onClick={() => onSelect(rowId)}
      onKeyDown={(e: KeyEvent) => {
        if (e.target === e.currentTarget) {
          e.key === " " && onSelect(rowId);
          e.key === "Enter" && onActivate(rowId);
        }
      }}
    >
      <DataGridCell width={nameWidth}>
        <View className={`tdtt-name tdtt-level-${depth}`}>
          <View aria-hidden={true} className="tdtt-spacer"></View>
          <Text className="tdtt-label">{name}</Text>
        </View>
      </DataGridCell>
      {children}
    </View>
  );
}

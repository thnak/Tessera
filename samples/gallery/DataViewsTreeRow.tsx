// SPDX-License-Identifier: MIT

// One leaf of the long TreeTable on the data views gallery page (DataViewsPage.tsx): a component
// with scalar props so a VirtualList item template can hold it (#1219).

import { TreeTableLeaf } from "./TreeTableLeaf";
import { DataGridCell } from "./DataGridCell";

export type DataViewsTreeRowProps = {
  id: int;
  selected: boolean;
  onSelect: (id: int) => void;
};

export function DataViewsTreeRow({ id, selected, onSelect }: DataViewsTreeRowProps) {
  return (
    <TreeTableLeaf
      rowId={id}
      index={id - 1}
      name={`entry-${id}`}
      nameWidth={260}
      selected={selected}
      onSelect={(k: int) => onSelect(k)}
    >
      <DataGridCell width={90} align="end"><Text>{`${id * 3} kB`}</Text></DataGridCell>
    </TreeTableLeaf>
  );
}

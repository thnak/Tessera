// SPDX-License-Identifier: MIT

// One row of the DataGrid gallery page (DataGridPage.tsx): a component with scalar props so a
// VirtualList item template can hold it (#1219). The cells are the row's cell template: a name, a
// status badge and a right-aligned score, each `DataGridCell` taking the width of its column.

import { DataGridRow } from "./DataGridRow";
import { DataGridCell } from "./DataGridCell";
import { Badge } from "./Badge";

export type DataGridDemoRowProps = {
  id: int;
  index: int;
  selected: boolean;
  nameWidth: int;
  scoreWidth: int;
  onSelect: (id: int) => void;
};

export function DataGridDemoRow({
  id,
  index,
  selected,
  nameWidth,
  scoreWidth,
  onSelect,
}: DataGridDemoRowProps) {
  return (
    <DataGridRow
      rowId={id}
      index={index}
      label={`Account ${id}`}
      selectable={true}
      selected={selected}
      onSelect={(k: int) => onSelect(k)}
    >
      <DataGridCell width={nameWidth}><Text>{`Account ${id}`}</Text></DataGridCell>
      <DataGridCell>
        <Badge
          label={id === 3 || id === 7 ? "Review" : "Active"}
          tone={id === 3 || id === 7 ? "warning" : "neutral"}
        />
      </DataGridCell>
      <DataGridCell width={scoreWidth} align="end"><Text>{130 - id * 7}</Text></DataGridCell>
    </DataGridRow>
  );
}

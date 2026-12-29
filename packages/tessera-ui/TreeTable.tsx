// SPDX-License-Identifier: MIT

// `TreeTable`, a data grid whose rows form a hierarchy (docs/specs/components/TreeTable.md). It is
// a `DataGrid` frame: the header is a `DataGridHeader` with `DataGridHeadCell`s, the body is a
// `View role="rowgroup" focusGroup="vertical"` or a `VirtualList role="rowgroup"`, and each row is a
// `TreeTableRow` (has children) or a `TreeTableLeaf`. The grid owns no data and no expansion state:
// the caller renders only the visible rows, in order, and flips `expanded` on `onToggle` (the same
// controlled model as `DataGrid`, so a `VirtualList` windows a long tree). `total` is the number of
// visible rows. Parts: those of `datagrid.css`, plus `tree-table.css`.
//
// Accessibility: a `treegrid` named by `label`; each row is a `row` with `aria-level`, a branch
// row also `aria-expanded`.

import { Children } from "tessera";
import { DataGrid } from "./DataGrid";

export type TreeTableProps = {
  label: string;
  total: int;
  columnCount: int;
  density?: string;
  scroll?: boolean;
  selectable?: string;
  loading?: boolean;
  loadingLabel?: string;
  emptyLabel?: string;
  children: Children;
};

export function TreeTable({
  label,
  total,
  columnCount,
  density = "comfortable",
  scroll = false,
  selectable = "single",
  loading = false,
  loadingLabel = "Loading",
  emptyLabel = "No rows",
  children,
}: TreeTableProps) {
  return (
    <DataGrid
      label={label}
      total={total}
      columnCount={columnCount}
      density={density}
      scroll={scroll}
      tree={true}
      selectable={selectable}
      loading={loading}
      loadingLabel={loadingLabel}
      emptyLabel={emptyLabel}
    >
      {children}
    </DataGrid>
  );
}

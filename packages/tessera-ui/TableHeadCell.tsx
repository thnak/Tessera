// SPDX-License-Identifier: MIT

// `TableHeadCell`, a column header of a header `TableRow` (docs/specs/components/Table.md). Same
// props and layout as `TableCell` (`align`: "start", "center", "end"); the only difference is
// `role="columnheader"` and the bold look from the header row. Parts: `ttbl-cell`, `ttbl-hcell`.

import { Children } from "tessera";

export type TableHeadCellProps = { align?: string; children: Children };

export function TableHeadCell({ align = "start", children }: TableHeadCellProps) {
  return (
    <View role="columnheader" className={`ttbl-cell ttbl-hcell ttbl-cell-${align}`}>
      {children}
    </View>
  );
}

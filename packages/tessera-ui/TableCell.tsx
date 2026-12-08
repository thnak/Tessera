// SPDX-License-Identifier: MIT

// `TableCell`, a body cell of a `TableRow` (docs/specs/components/Table.md). Content is the Children
// slot (usually a `<Text>`). `align` is "start" (default), "center" or "end" on the inline axis, so a
// numeric column is "end" and mirrors in right-to-left. Parts: `ttbl-cell` and
// `ttbl-cell-<align>`, from `table.css`. Accessibility: `role="cell"`.

import { Children } from "tessera";

export type TableCellProps = { align?: string; children: Children };

export function TableCell({ align = "start", children }: TableCellProps) {
  return (
    <View role="cell" className={`ttbl-cell ttbl-cell-${align}`}>
      {children}
    </View>
  );
}

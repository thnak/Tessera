// SPDX-License-Identifier: MIT

// `Table`, the static data table of the Instrument library (ADR-064 tier 3, docs/specs/components/Table.md).
// A named `table` whose rows are `TableRow`s (TableRow.tsx) in the Children slot; cells are
// `TableCell` and `TableHeadCell`. Presentational: it owns no state, no sorting and no selection.
// `caption` is both the accessible name and, with `showCaption`, a visible title above the grid.
// Parts: `ttbl` and `ttbl-caption` (the rows and cells are in `table.css` too).
//
// Layout: every row is a flex row and every cell `flex: 1 1 0`, so the columns share the width
// equally. The HTML `table` engine is not used: each library component has a host node between
// the table and its rows, and a `display: table-row` host would not reach the table's children.
//
// Accessibility: `role="table"` named by `caption`; rows are `row`, header cells `columnheader`,
// body cells `cell`. The table is not focusable; there is nothing to operate.

import { Children } from "tessera";

export type TableProps = { caption: string; showCaption?: boolean; children: Children };

export function Table({ caption, showCaption = true, children }: TableProps) {
  return (
    <View role="table" aria-label={caption} className="ttbl">
      {showCaption && (
        <View className="ttbl-caption">
          <Text>{caption}</Text>
        </View>
      )}
      {children}
    </View>
  );
}

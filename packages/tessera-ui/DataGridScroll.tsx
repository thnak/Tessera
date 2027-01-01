// SPDX-License-Identifier: MIT

// `DataGridScroll`, the sideways scroller of a wide `DataGrid` (DataGrid.tsx,
// docs/specs/components/DataGrid.md). It wraps the `DataGridHeader` and the body, so both scroll
// together, and it is what pinned columns stay in view against: inside it a head or body cell with
// `pin` `"start"` or `"end"` (and the select column) is `position: sticky`, held `pinOffset` px from
// that edge. Rows grow to the width of their columns, so give every column a `width` or expect the
// flexible ones to take their content width. A grid that never scrolls sideways does not need it.
//
// A `presentation` box: the grid, its row groups and rows read as before. Parts: `tdg-hscroll`,
// from `datagrid.css`.

import { Children } from "tessera";

export type DataGridScrollProps = {
  children: Children;
};

export function DataGridScroll({ children }: DataGridScrollProps) {
  return (
    <Scroll axis="x" role="presentation" className="tdg-hscroll">
      {children}
    </Scroll>
  );
}

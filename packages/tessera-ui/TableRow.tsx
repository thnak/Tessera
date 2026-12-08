// SPDX-License-Identifier: MIT

// `TableRow`, one row of a `Table` (docs/specs/components/Table.md). The cells are the Children
// slot. `header` marks the header row (sunken surface, bold), `striped` the alternate band of a
// zebra table (the caller sets it on every second row: a component cannot read its sibling index),
// `selected` the highlighted row (raised surface and an accent edge, `aria-selected`). A row is
// display-only: it takes no focus and has no callback. Parts: `ttbl-row`, `ttbl-row-head`,
// `ttbl-row-alt`, `ttbl-row-on`, from `table.css`.

import { Children } from "tessera";

export type TableRowProps = {
  header?: boolean;
  striped?: boolean;
  selected?: boolean;
  children: Children;
};

export function TableRow({
  header = false,
  striped = false,
  selected = false,
  children,
}: TableRowProps) {
  return (
    <View
      role="row"
      aria-selected={selected}
      className={`ttbl-row ${header ? "ttbl-row-head" : "ttbl-row-body"} ${striped ? "ttbl-row-alt" : "ttbl-row-plain"} ${selected ? "ttbl-row-on" : "ttbl-row-off"}`}
    >
      {children}
    </View>
  );
}

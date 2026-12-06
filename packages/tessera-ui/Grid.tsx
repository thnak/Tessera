// SPDX-License-Identifier: MIT

// `Grid`, the tier-1 track container (ADR-064 item 3, docs/specs/components/Grid.md): a box whose
// children flow on a CSS Grid track list. The engine implements the grid itself
// (docs/specs/grid-v1.md, `GridEngine`), so the component only writes the declarations: the sheet
// makes the box a grid, and the `columns` prop becomes the `grid-template-columns` track list
// inline, because a track list is computed text rather than a fixed rule.
//
// Presentational: it adds layout, not semantics, and keeps no state. `columns` is the count of
// equal `fr` tracks; a caller that needs mixed tracks writes the declaration itself and uses the
// `tgrd` class. `gap` is "none", "sm", "md" (default) or "lg" (space tokens 0, 1, 2 and 4).
//
// Accessibility: the box has no role of its own; it is a layout container and its children keep
// their own semantics and reading order.

import { Children } from "tessera";

export type GridProps = {
  // The number of equal-width tracks; 1 to 12.
  columns?: int;
  gap?: string;
  children: Children;
};

export function Grid({ columns = 2, gap = "md", children }: GridProps) {
  return (
    <View
      className={`tgrd tgrd-gap-${gap}`}
      style={{ display: "grid", gridTemplateColumns: `repeat(${columns}, 1fr)` }}
    >
      {children}
    </View>
  );
}

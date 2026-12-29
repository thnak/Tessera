// SPDX-License-Identifier: MIT

// `Masonry`, a wall of items of different heights (docs/specs/components/Masonry.md). The engine lays
// it out (`display: grid-lanes`, docs/specs/grid-lanes-v1.md): each child takes the currently
// shortest lane. `columns` is the number of equal lanes (1 to 12); `minColumnWidth` above 0 replaces
// it with as many lanes of at least that many px as fit (`repeat(auto-fill, minmax())`). `gap` is
// "none", "sm", "md" (default) or "lg". Presentational, no state, not virtualized.
//
// Accessibility: no role of its own. Placement does not reorder: focus and reading order stay the
// document order of the children.

import { Children } from "tessera";

export type MasonryProps = {
  columns?: int;
  minColumnWidth?: int;
  gap?: string;
  children: Children;
};

export function Masonry({ columns = 3, minColumnWidth = 0, gap = "md", children }: MasonryProps) {
  return (
    <View
      className={`tmas tmas-gap-${gap}`}
      style={{
        gridTemplateColumns:
          minColumnWidth > 0
            ? `repeat(auto-fill, minmax(${minColumnWidth}px, 1fr))`
            : `repeat(${columns}, 1fr)`,
      }}
    >
      {children}
    </View>
  );
}

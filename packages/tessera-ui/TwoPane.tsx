// SPDX-License-Identifier: MIT

// `TwoPane`, the foldable layout of the library (docs/specs/components/TwoPane.md, safe-area-v1.md
// section 4): two `ReactNode` named slots ([ADR-131]), one per side of a separating fold or hinge.
//
// Laid out by `two-pane.css` from the engine's viewport-segment environment and media features
// (`@media (horizontal-viewport-segments: 2)`/`(vertical-viewport-segments: 2)` and
// `env(viewport-segment-width ...)`/`env(viewport-segment-height ...)`, ADR-074): on a flat
// screen or unfolded display the two panes stack in one column; on a vertical-hinge (book) fold
// they sit side by side with the hinge band between them, and on a horizontal-hinge (tabletop)
// fold they sit top and bottom. The `first` pane takes the first segment (left or top) and the
// `second` pane the second one. Each pane is a flex column that grows inside its segment.
//
// The component has no state, no handlers and no role of its own: the panes carry the caller's
// roles when they need one, and an absent slot draws nothing.

import type { ReactNode } from "react";

export type TwoPaneProps = {
  first?: ReactNode;
  second?: ReactNode;
};

export function TwoPane({ first, second }: TwoPaneProps) {
  return (
    <View className="ttp">
      {first && <View className="ttp-pane ttp-pane-first">{first}</View>}
      {second && <View className="ttp-pane ttp-pane-second">{second}</View>}
    </View>
  );
}

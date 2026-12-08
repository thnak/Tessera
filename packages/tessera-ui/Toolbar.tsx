// SPDX-License-Identifier: MIT

// `Toolbar`, the labelled row of actions of the Instrument library (issue #240, ADR-047). Children are
// action controls (`Button`, `IconButton`, `ToggleButton`, ...), optionally gathered in a
// `ToolbarGroup` (ToolbarGroup.tsx) and split by a `ToolbarSeparator` (ToolbarSeparator.tsx). Parts
// and look: `toolbar.css` (`ttb`). It owns no state.
//
// Accessibility: `role="toolbar"` named by the required `label`. It is a
// `focusGroup="horizontal"`: the controls are one Tab stop, Left and Right rove, Home and End jump
// (WAI-ARIA toolbar pattern). The row mirrors in RTL. A vertical toolbar is not offered because
// `focusGroup` is a literal prop and cannot follow a prop.

import { Children } from "tessera";

export type ToolbarProps = { label: string; children: Children };

export function Toolbar({ label, children }: ToolbarProps) {
  return (
    <View role="toolbar" aria-label={label} focusGroup="horizontal" className="ttb">
      {children}
    </View>
  );
}

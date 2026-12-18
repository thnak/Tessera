// SPDX-License-Identifier: MIT

// `Tabs`, the labelled `tablist` of the Instrument library (issue #240, stage 1, ADR-047): a row
// (or column) of `Tab`s (Tab.tsx) in the Children slot, parts and look in `tabs.css`. It owns no
// state; the caller keeps the selected index, tells each Tab whether it is selected and renders
// the matching `TabPanel` (TabPanel.tsx). `orientation` is `horizontal` (default) or `vertical`
// (issue #1077); both are a `focusGroup` of that axis: one Tab stop, arrows of the axis rove and
// select (selection follows focus, the WAI-ARIA automatic activation), Home and End move only.
// The `focusGroup` value is a conditional expression applied as dynamic metadata at run time
// (codegen supports expressions on it since #1077), and `aria-orientation` states the axis.

import { Children } from "tessera";

export type TabsProps = { label: string; orientation?: string; children: Children };

export function Tabs({ label, orientation = "horizontal", children }: TabsProps) {
  const vertical = orientation === "vertical";
  const axis = vertical ? "vertical" : "horizontal";
  return (
    <View
      role="tablist"
      aria-label={label}
      aria-orientation={axis}
      focusGroup={axis}
      className={`ttabs ttabs-${axis}`}
    >
      {children}
    </View>
  );
}

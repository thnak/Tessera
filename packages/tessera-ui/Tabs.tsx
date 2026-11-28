// SPDX-License-Identifier: MIT

// `Tabs`, the labelled `tablist` of the Instrument library (issue #240, stage 1, ADR-047): a row of
// `Tab`s (Tab.tsx) in the Children slot, parts and look in `tabs.css`. It owns no state; the caller
// keeps the selected index, tells each Tab whether it is selected and renders the matching
// `TabPanel` (TabPanel.tsx). It is a `focusGroup="horizontal"`: one Tab stop, Left and Right rove
// and select (selection follows focus, the WAI-ARIA automatic activation), Home and End move only.

import { Children } from "tessera";

export type TabsProps = { label: string; children: Children };

export function Tabs({ label, children }: TabsProps) {
  return (
    <View role="tablist" aria-label={label} focusGroup="horizontal" className="ttabs">
      {children}
    </View>
  );
}

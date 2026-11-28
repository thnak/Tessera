// SPDX-License-Identifier: MIT

// `TabPanel`, the `tabpanel` a `Tab` selects (issue #240, stage 1, ADR-047). The caller renders the
// panel of the selected tab only, named by the tab's `label`; the panel is a plain padded box
// (`ttabs-panel`, `tabs.css`) with no state of its own.

import { Children } from "tessera";

export type TabPanelProps = { label: string; children: Children };

export function TabPanel({ label, children }: TabPanelProps) {
  return <View role="tabpanel" aria-label={label} className="ttabs-panel">{children}</View>;
}

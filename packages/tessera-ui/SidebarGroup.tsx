// SPDX-License-Identifier: MIT

// `SidebarGroup`, a captioned section of a `Sidebar` (Sidebar.tsx). The caption is visible text
// (hidden in the collapsed rail, where a hairline stays). Parts: `tsbg`, `tsbg-caption`, from
// `sidebar.css`.
//
// Accessibility: `role="group"` named by the required `label`; the visible caption repeats it.

import { Children } from "tessera";

export type SidebarGroupProps = { label: string; children: Children };

export function SidebarGroup({ label, children }: SidebarGroupProps) {
  return (
    <View role="group" aria-label={label} className="tsbg">
      <Text className="tsbg-caption">{label}</Text>
      {children}
    </View>
  );
}

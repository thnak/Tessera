// SPDX-License-Identifier: MIT

// `PropertyGroup`, a collapsible category of a `PropertyGrid` (docs/specs/components/PropertyGrid.md).
// The header button flips the group; a closed body is `display: none`, so its editors leave layout,
// focus and the accessibility tree. `defaultExpanded` is the initial state; the group owns it after.
// Parts: `tpgr-group`, `tpgr-head`, `tpgr-twisty`, `tpgr-title`, `tpgr-body`.
//
// Accessibility: a focusable `button` header with `aria-expanded` over a `group` named `label`.

import { Children, useState } from "tessera";

export type PropertyGroupProps = { label: string; defaultExpanded?: boolean; children: Children };

export function PropertyGroup({ label, defaultExpanded = true, children }: PropertyGroupProps) {
  const [open, setOpen] = useState<boolean>(defaultExpanded);
  return (
    <View className={`tpgr-group ${open ? "tpgr-open" : "tpgr-closed"}`}>
      <View
        role="button"
        tabIndex={0}
        aria-label={label}
        aria-expanded={open}
        className="tpgr-head"
        onClick={() => setOpen(!open)}
      >
        <View aria-hidden={true} className="tpgr-twisty"><Text>{open ? "-" : "+"}</Text></View>
        <Text className="tpgr-title">{label}</Text>
      </View>
      <View
        role="group"
        aria-label={label}
        className="tpgr-body"
        style={{ display: open ? "flex" : "none" }}
      >
        {children}
      </View>
    </View>
  );
}

// SPDX-License-Identifier: MIT

// `Sidebar`, the vertical navigation landmark of the Instrument library, also the collapsed
// NavigationRail (issue #240, ADR-047). Children are `SidebarItem`s (SidebarItem.tsx) and
// `SidebarGroup`s (SidebarGroup.tsx). It owns no state: the caller keeps the selected item and the
// `collapsed` flag. Parts and look: `sidebar.css` (`tsb`).
//
// `collapsed` narrows it to an icon rail. A component cannot pass a prop into children it did not
// create, so the rail is a class on the root (`tsb-collapsed`) and `sidebar.css` hides the item
// labels with a descendant rule; the accessible names are unaffected.
//
// Accessibility: `role="navigation"` named by the required `label`. Items are Tab stops in order
// (a nav list is not a roving group).

import { Children } from "tessera";

export type SidebarProps = { label: string; collapsed?: boolean; children: Children };

export function Sidebar({ label, collapsed = false, children }: SidebarProps) {
  return (
    <View
      role="navigation"
      aria-label={label}
      className={`tsb ${collapsed ? "tsb-collapsed" : "tsb-expanded"}`}
    >
      {children}
    </View>
  );
}

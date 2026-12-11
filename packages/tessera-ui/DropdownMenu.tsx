// SPDX-License-Identifier: MIT

// `DropdownMenu`, the catalogue name of the action menu button (docs/specs/components/DropdownMenu.md).
// The behavior is `Menu` (Menu.tsx, docs/specs/components/Menu.md, ADR-081): a trigger that opens a
// non-modal popup of `MenuItem`s, grouped by `MenuGroup` and split by `MenuSeparator`, all written in
// the Children slot. This component is a thin alias so the catalogue name and the shipped name both
// resolve: it renders one `Menu` and forwards its `children` into Menu's slot (ADR-131), so it adds
// no state and no markup of its own, the parts are `Menu`'s (`tmenu`, `tmenu-trigger`,
// `tmenu-popup`, ..., from `menu.css`) and a theme styles one set.
//
// Accessibility: the trigger is a `button` named by `label` with `aria-expanded`; the popup is a
// `menu`; the items are `menuitem`s (see Menu).

import { Children } from "tessera";
import { Menu } from "./Menu";

export type DropdownMenuProps = {
  label: string;
  triggerLabel?: string;
  disabled?: boolean;
  align?: string;
  children: Children;
};

export function DropdownMenu({
  label,
  triggerLabel = "",
  disabled = false,
  align = "start",
  children,
}: DropdownMenuProps) {
  return (
    <Menu label={label} triggerLabel={triggerLabel} disabled={disabled} align={align}>
      {children}
    </Menu>
  );
}

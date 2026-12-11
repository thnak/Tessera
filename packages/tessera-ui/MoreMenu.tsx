// SPDX-License-Identifier: MIT

// `MoreMenu`, the overflow ("...") action menu (docs/specs/components/MoreMenu.md): a compact trigger
// that opens a popup of `MenuItem`s for the secondary actions of a row or a card. It renders one
// `Menu` (Menu.tsx) with a fixed ellipsis trigger text and forwards its `children` into Menu's slot
// (ADR-131), so the popup, roving focus, typeahead, dismissal and parts are Menu's (`menu.css`).
// `label` is the accessible name of both the trigger and the popup and defaults to "More actions",
// because the visible glyph alone names nothing.
//
// Accessibility: a `button` named by `label` with `aria-expanded`; the popup is a `menu`.

import { Children } from "tessera";
import { Menu } from "./Menu";

export type MoreMenuProps = {
  label?: string;
  disabled?: boolean;
  align?: string;
  children: Children;
};

export function MoreMenu({
  label = "More actions",
  disabled = false,
  align = "end",
  children,
}: MoreMenuProps) {
  return (
    <Menu label={label} triggerLabel="..." disabled={disabled} align={align}>
      {children}
    </Menu>
  );
}

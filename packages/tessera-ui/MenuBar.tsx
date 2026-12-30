// SPDX-License-Identifier: MIT

// `MenuBar`, the in-window application menu bar (docs/specs/components/MenuBar.md, WAI-ARIA menubar
// pattern): a row of titles (MenuBarMenu.tsx), each opening a menu of `MenuItem`s. It is data
// driven (`menus`, typed records, ADR-103) and owns the one open index, because a slot child cannot
// read its parent (no context, component-model-v1.md section 1) and moving from an open menu to its
// neighbour needs both. `onSelect(menu, item)` reports 1-based positions, and
// `onSelectSub(menu, item, sub)` a command of a row's submenu (`items`).
//
// The bar is a `focusGroup="horizontal"`: one Tab stop, Left and Right rove, Home and End jump,
// typing a letter moves to the next title that starts with it. A click, Enter, Space or ArrowDown
// opens a title's menu (ArrowUp on its last row); while one is open, hovering another title, or
// ArrowLeft/ArrowRight inside the popup, moves to it (wrapping). F10 or a lone Alt moves focus to
// the bar (the router's default action). It is not the system menu bar (platform-shell-v1.md
// section 6) and registers no accelerator: `shortcut` is a text hint.
//
// Accessibility: `menubar` named by `label`; each title is a `menuitem` with `aria-haspopup="menu"`
// and `aria-expanded`; each popup is a `menu` named by its title.

import { useState } from "tessera";
import { MenuBarMenu } from "./MenuBarMenu";
import type { MenuBarCommand } from "./MenuBarMenu";

export type MenuBarEntry = { label: string; items: MenuBarCommand[] };

export type MenuBarProps = {
  label: string;
  menus: MenuBarEntry[];
  onSelect?: (menu: int, item: int) => void;
  onSelectSub?: (menu: int, item: int, sub: int) => void;
};

export function MenuBar({ label, menus, onSelect, onSelectSub }: MenuBarProps) {
  const [openMenu, setOpenMenu] = useState<int>(0);
  return (
    <View
      role="menubar"
      aria-label={label}
      focusGroup="horizontal"
      typeahead
      className="tmenubar"
      windowing="off"
    >
      {menus.map((menu, i) => (
        <MenuBarMenu
          key={i}
          label={menu.label}
          items={menu.items}
          position={i + 1}
          open={openMenu === i + 1}
          anyOpen={openMenu !== 0}
          onOpen={(position: int) => setOpenMenu(position)}
          onStep={(delta: int) =>
            setOpenMenu(
              delta > 0 ? (openMenu >= menus.length ? 1 : openMenu + 1) : (
                openMenu <= 1 ? menus.length : openMenu - 1
              )
            )}
          onSelect={(menuPosition: int, item: int) => onSelect && onSelect(menuPosition, item)}
          onSelectSub={(menuPosition: int, item: int, sub: int) =>
            onSelectSub && onSelectSub(menuPosition, item, sub)}
        />
      ))}
    </View>
  );
}

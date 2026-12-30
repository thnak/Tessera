// SPDX-License-Identifier: MIT

// `MenuBarRow`, one command row of a `MenuBarMenu` (MenuBarMenu.tsx): a `MenuItem`, with a
// submenu of `items` when there are any. It is its own component so the submenu loops over a plain
// list prop.

import { MenuItem } from "./MenuItem";

export type MenuBarSubCommand = { label: string; shortcut: string; disabled: boolean };

export type MenuBarRowProps = {
  label: string;
  shortcut: string;
  disabled: boolean;
  items: MenuBarSubCommand[];
  takeFocus: boolean;
  menuOpen: boolean;
  onExit: (step: int) => void;
  onSelect: () => void;
  onSelectSub: (sub: int) => void;
};

export function MenuBarRow({
  label,
  shortcut,
  disabled,
  items,
  takeFocus,
  menuOpen,
  onExit,
  onSelect,
  onSelectSub,
}: MenuBarRowProps) {
  return (
    <MenuItem
      label={label}
      shortcut={shortcut}
      disabled={disabled}
      submenu={items.length > 0}
      takeFocus={takeFocus}
      menuOpen={menuOpen}
      onSubmenuExit={(step: int) => onExit(step)}
      onSelect={() => onSelect()}
    >
      <View role="presentation" windowing="off">
        {items.map((sub, i) => (
          <MenuItem
            key={i}
            label={sub.label}
            shortcut={sub.shortcut}
            disabled={sub.disabled}
            onSelect={() => onSelectSub(i + 1)}
          />
        ))}
      </View>
    </MenuItem>
  );
}

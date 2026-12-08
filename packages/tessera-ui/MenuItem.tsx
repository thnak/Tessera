// SPDX-License-Identifier: MIT

// `MenuItem`, one action row of a `Menu` (Menu.tsx, docs/specs/components/Menu.md): `label` names the
// action, `shortcut` is an optional hint drawn at the trailing edge (text only; it registers no
// accelerator). It is presentational: an activation (click, Enter or Space) calls `onSelect` once and
// a disabled item never calls it. The Menu closes itself when the activation bubbles up to its popup,
// so the item needs no close callback. Parts: `tmenu-item`, `tmenu-item-label`, `tmenu-item-shortcut`,
// from `menu.css`.
//
// Accessibility: a focusable `menuitem` named by `label` (the name typeahead matches) that reports
// `aria-disabled`; a disabled item is skipped by the arrow keys. `menuitem` is not in
// `ClickSynthesizer::keyboard_activatable`, so Enter and Space are handled by the item's own
// `onKeyDown`, as in `Item`.

import { KeyEvent } from "tessera";

export type MenuItemProps = {
  label: string;
  shortcut?: string;
  disabled?: boolean;
  onSelect?: () => void;
};

export function MenuItem({ label, shortcut = "", disabled = false, onSelect }: MenuItemProps) {
  return (
    <View
      role="menuitem"
      tabIndex={0}
      aria-label={label}
      aria-disabled={disabled}
      className={`tmenu-item ${disabled ? "tmenu-item-disabled" : "tmenu-item-enabled"}`}
      onClick={() => !disabled && onSelect && onSelect()}
      onKeyDown={(e: KeyEvent) =>
        (e.key === "Enter" || e.key === " ") && !disabled && onSelect && onSelect()}
    >
      <Text className="tmenu-item-label">{label}</Text>
      {shortcut !== "" && <Text className="tmenu-item-shortcut">{shortcut}</Text>}
    </View>
  );
}

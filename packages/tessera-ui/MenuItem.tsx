// SPDX-License-Identifier: MIT

// `MenuItem`, one action row of a `Menu` (Menu.tsx, docs/specs/components/Menu.md): `label` names the
// action, `shortcut` is an optional hint drawn at the trailing edge (text only; it registers no
// accelerator). It is presentational: an activation (click, Enter or Space) calls `onSelect` once and
// a disabled item never calls it. The Menu closes itself when the activation bubbles up to its popup,
// so the item needs no close callback. Parts: `tmenu-item`, `tmenu-item-label`,
// `tmenu-item-shortcut`, `tmenu-item-chevron` and `tmenu-submenu`, from `menu.css`.
//
// A disabled item stops its click and Enter/Space (`e.stopPropagation()`, ADR-098) so they never
// reach the popup: the menu stays open, as it does for the keyboard, where a disabled item cannot
// hold focus.
//
// Submenu (ADR-098): with `submenu` the item opens a nested menu holding its children (`MenuItem`s,
// `MenuGroup`s, `MenuSeparator`s) to its end side, aligned to its start. A click, Enter, Space or
// ArrowRight opens it and stops there, so the parent menu stays open; ArrowLeft, Escape or a press
// outside closes it and focus returns to the item. `onSelect` is not called by a submenu item: its
// entries have their own. Choosing an entry closes the submenu only; the parent closes on Escape, an
// outside press or its next activation (no context reaches a slot child's Menu, so the child cannot
// close it).
//
// Accessibility: a focusable `menuitem` named by `label` (the name typeahead matches) that reports
// `aria-disabled`, and for a submenu `aria-haspopup="menu"` and `aria-expanded`; a disabled item
// is skipped by the arrow keys. `menuitem` is not in `ClickSynthesizer::keyboard_activatable`, so
// Enter and Space are handled by the item's own `onKeyDown`, as in `Item`.

import { Children, ClickEvent, KeyEvent, useRef, useState } from "tessera";

export type MenuItemProps = {
  label: string;
  shortcut?: string;
  disabled?: boolean;
  submenu?: boolean;
  onSelect?: () => void;
  children: Children;
};

export function MenuItem({
  label,
  shortcut = "",
  disabled = false,
  submenu = false,
  onSelect,
  children,
}: MenuItemProps) {
  const [subOpen, setSubOpen] = useState<bool>(false);
  const itemRef = useRef<View>(null);
  return (
    <View
      ref={itemRef}
      role="menuitem"
      tabIndex={0}
      aria-label={label}
      aria-disabled={disabled}
      aria-haspopup={submenu ? "menu" : "false"}
      aria-expanded={subOpen ? "true" : "false"}
      className={`tmenu-item ${disabled ? "tmenu-item-disabled" : "tmenu-item-enabled"}`}
      onClick={(e: ClickEvent) => {
        (disabled || submenu) && e.stopPropagation();
        !disabled && submenu && setSubOpen(!subOpen);
        !disabled && !submenu && onSelect && onSelect();
      }}
      onKeyDown={(e: KeyEvent) => {
        (e.key === "Enter" || e.key === " ") && (disabled || submenu) && e.stopPropagation();
        (e.key === "Enter" || e.key === " " || e.key === "ArrowRight") &&
          !disabled &&
          submenu &&
          setSubOpen(true);
        (e.key === "Enter" || e.key === " ") && !disabled && !submenu && onSelect && onSelect();
      }}
    >
      <Text className="tmenu-item-label">{label}</Text>
      {shortcut !== "" && <Text className="tmenu-item-shortcut">{shortcut}</Text>}
      {submenu && <Text className="tmenu-item-chevron" aria-hidden={true}>{">"}</Text>}
      <Overlay
        open={subOpen && submenu && !disabled}
        anchor={itemRef}
        layer="overlay"
        side="end"
        align="start"
        gap={2}
        focus="content"
        id="submenu"
        onDismiss={() => setSubOpen(false)}
      >
        <View
          role="menu"
          aria-label={label}
          focusGroup="vertical"
          typeahead
          className="tmenu-popup tmenu-submenu"
          onClick={() => setSubOpen(false)}
          onKeyDown={(e: KeyEvent) =>
            (e.key === "Enter" || e.key === " " || e.key === "ArrowLeft") && setSubOpen(false)}
        >
          {children}
        </View>
      </Overlay>
    </View>
  );
}

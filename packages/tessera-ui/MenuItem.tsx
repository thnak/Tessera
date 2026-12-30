// SPDX-License-Identifier: MIT

// `MenuItem`, one action row of a `Menu` (Menu.tsx, docs/specs/components/Menu.md): `label` names the
// action, `shortcut` is an optional hint drawn at the trailing edge (text only; it registers no
// accelerator). It is presentational: an activation (click, Enter or Space) calls `onSelect` once and
// a disabled item never calls it. The Menu closes itself when the activation bubbles up to its popup,
// so the item needs no close callback. Parts: `tmenu-item`, `tmenu-item-label`,
// `tmenu-item-shortcut`, `tmenu-item-chevron` and `tmenu-submenu`, from `menu.css`.
//
// A disabled item stops its click and Enter/Space (`e.stopPropagation()`, ADR-100) so they never
// reach the popup: the menu stays open, as it does for the keyboard, where a disabled item cannot
// hold focus.
//
// Submenu (ADR-100, issue #1890): with `submenu` the item opens a nested menu holding its children
// (`MenuItem`s, `MenuGroup`s, `MenuSeparator`s) to its end side, aligned to its start. A click,
// Enter, Space or ArrowRight opens it and stops there, so the parent menu stays open; ArrowLeft,
// Escape or a press outside closes it and focus returns to the item. `onSelect` is not called by a
// submenu item: its entries have their own. Choosing an entry closes the submenu only; the parent
// closes on Escape, an outside press or its next activation (no context reaches a slot child's Menu,
// so the child cannot close it).
//
// Hover intent (issue #1890, docs/specs/use-menu-aim-v1.md): while the pointer is on the item the
// submenu opens; `useMenuAim` keeps it open through the diagonal trip to the panel and ignores
// sibling hovers inside that triangle. Leaving the triangle closes it immediately; pausing inside
// the triangle for `idleMs` (150 ms) is reported as `idle` and lets the item under the pointer take
// over. Keyboard-opened submenus stay open until their own close key or dismissal, so pointer
// travel never closes a keyboard choice. Touch never hovers (the engine only fires hover events
// for mouse and pen), so click remains the touch path.
//
// Accessibility: a focusable `menuitem` named by `label` (the name typeahead matches) that reports
// `aria-disabled`, and for a submenu `aria-haspopup="menu"` and `aria-expanded`; a disabled item
// is skipped by the arrow keys. The engine turns Enter and Space on a focused `menuitem` into a click
// (`ClickSynthesizer::keyboard_activatable`), so the item has one handler, `onClick`, for the pointer
// and the keyboard; ArrowRight opens a submenu.

import { Children, ClickEvent, KeyEvent, useEffect, useMenuAim, useRef, useState } from "tessera";

export type MenuItemProps = {
  label: string;
  shortcut?: string;
  disabled?: boolean;
  submenu?: boolean;
  // Takes focus when it becomes true (a menu bar title's ArrowUp opens its menu on the last item).
  takeFocus?: boolean;
  // False closes the submenu: the menu around the item closed.
  menuOpen?: boolean;
  // A key in the submenu that is for the menu bar around it: 1 is the arrow toward the next menu,
  // 0 is Tab, F10 or Alt, which close every level.
  onSubmenuExit?: (step: int) => void;
  onSelect?: () => void;
  children: Children;
};

export function MenuItem({
  label,
  shortcut = "",
  disabled = false,
  submenu = false,
  takeFocus = false,
  menuOpen = true,
  onSubmenuExit,
  onSelect,
  children,
}: MenuItemProps) {
  const [subOpen, setSubOpen] = useState<bool>(false);
  const [hoverOpen, setHoverOpen] = useState<bool>(false);
  const itemRef = useRef<View>(null);
  const panelRef = useRef<View>(null);
  const aim = useMenuAim(itemRef, panelRef, {
    active: submenu && !disabled && (subOpen || hoverOpen),
    idleMs: 150,
  });
  useEffect(() => {
    takeFocus && itemRef.focus();
  }, [takeFocus]);
  useEffect(() => {
    if (!menuOpen) {
      setSubOpen(false);
      setHoverOpen(false);
    }
  }, [menuOpen]);
  useEffect(() => {
    if (submenu && !disabled && aim.hovered && !aim.blocked) {
      setHoverOpen(true);
    }
    if (aim.leaving || aim.idle) {
      setHoverOpen(false);
    }
  }, [submenu, disabled, aim.hovered, aim.blocked, aim.leaving, aim.idle]);
  return (
    <View
      ref={itemRef}
      role="menuitem"
      tabIndex={0}
      aria-label={label}
      aria-disabled={disabled}
      aria-haspopup={submenu ? "menu" : "false"}
      aria-expanded={!submenu ? "" : subOpen || hoverOpen ? "true" : "false"}
      className={`tmenu-item ${disabled ? "tmenu-item-disabled" : "tmenu-item-enabled"}`}
      onClick={(e: ClickEvent) => {
        (disabled || submenu) && e.stopPropagation();
        !disabled && submenu && setSubOpen(!subOpen);
        !disabled && submenu && setHoverOpen(false);
        !disabled && !submenu && onSelect && onSelect();
      }}
      onKeyDown={(e: KeyEvent) => {
        // The arrow toward the submenu, which is the left one in a right-to-left menu. Only for a
        // key on the item itself: the submenu's own keys bubble through here.
        const opens = e.target === e.currentTarget &&
          !disabled &&
          submenu &&
          (e.rtl ? e.key === "ArrowLeft" : e.key === "ArrowRight");
        opens && setSubOpen(true);
        opens && setHoverOpen(false);
        opens && e.stopPropagation();
      }}
    >
      <Text className="tmenu-item-label">{label}</Text>
      {shortcut !== "" && <Text className="tmenu-item-shortcut">{shortcut}</Text>}
      {submenu && <Text className="tmenu-item-chevron" aria-hidden={true}>{">"}</Text>}
      <Overlay
        open={submenu && !disabled && (subOpen || hoverOpen)}
        anchor={itemRef}
        layer="overlay"
        side="end"
        align="start"
        gap={2}
        focus="content"
        id="submenu"
        onDismiss={() => {
          setSubOpen(false);
          setHoverOpen(false);
        }}
      >
        <View
          ref={panelRef}
          role="menu"
          aria-label={label}
          focusGroup="vertical"
          typeahead
          className="tmenu-popup tmenu-submenu"
          onClick={() => {
            setSubOpen(false);
            setHoverOpen(false);
          }}
          onKeyDown={(e: KeyEvent) => {
            const back = e.rtl ? e.key === "ArrowRight" : e.key === "ArrowLeft";
            back && setSubOpen(false);
            back && setHoverOpen(false);
            back && e.stopPropagation();
            (e.rtl ? e.key === "ArrowLeft" : e.key === "ArrowRight") &&
              onSubmenuExit &&
              onSubmenuExit(1);
            (e.key === "Tab" || e.key === "F10" || e.key === "Alt") &&
              onSubmenuExit &&
              onSubmenuExit(0);
          }}
        >
          {children}
        </View>
      </Overlay>
    </View>
  );
}

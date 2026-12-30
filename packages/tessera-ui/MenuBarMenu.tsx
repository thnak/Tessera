// SPDX-License-Identifier: MIT

// `MenuBarMenu`, one title of a `MenuBar` (MenuBar.tsx) and its popup. It is presentational: the
// bar owns which menu is open and passes `open` down; the title asks for a change with
// `onOpen(position)` (0 closes) and `onStep(delta)`. The popup is the `Menu` popup: an `<Overlay>`
// (ADR-081) anchored to the title, a vertical roving `menu` of `MenuItem`s with typeahead, closed by
// an activation (which bubbles to the popup), Escape or a press outside. Parts: `tmenubar-title`,
// `tmenubar-title-open`, and Menu's `tmenu-popup`/`tmenu-item` (menu.css).

import { KeyEvent, useEffect, useRef } from "tessera";
import { MenuItem } from "./MenuItem";
export type MenuBarCommand = { label: string; shortcut: string; disabled: boolean };

export type MenuBarMenuProps = {
  label: string;
  items: MenuBarCommand[];
  position: int;
  open: boolean;
  anyOpen: boolean;
  onOpen: (position: int) => void;
  onStep: (delta: int) => void;
  onSelect: (menu: int, item: int) => void;
};

export function MenuBarMenu({
  label,
  items,
  position,
  open,
  anyOpen,
  onOpen,
  onStep,
  onSelect,
}: MenuBarMenuProps) {
  const titleRef = useRef<View>(null);
  // Focus the title first when this menu opens: the host records what had focus and returns there on
  // close, which is the previous title when the menu was opened by moving from a neighbour.
  useEffect(() => {
    open && titleRef.focus();
  }, [open]);
  return (
    <View
      ref={titleRef}
      role="menuitem"
      tabIndex={0}
      aria-label={label}
      aria-haspopup="menu"
      aria-expanded={open ? "true" : "false"}
      className={`tmenubar-title ${open ? "tmenubar-title-open" : "tmenubar-title-closed"}`}
      onClick={() => onOpen(open ? 0 : position)}
      onPointerEnter={() => anyOpen && !open && onOpen(position)}
      onKeyDown={(e: KeyEvent) => e.key === "ArrowDown" && onOpen(position)}
    >
      <Text className="tmenubar-title-label">{label}</Text>
      <Overlay
        open={open}
        anchor={titleRef}
        layer="overlay"
        side="bottom"
        align="start"
        gap={2}
        focus="content"
        id="menubar-menu"
        onDismiss={() => onOpen(0)}
      >
        <View
          role="menu"
          aria-label={label}
          focusGroup="vertical"
          typeahead
          className="tmenu-popup"
          windowing="off"
          onClick={() => onOpen(0)}
          onKeyDown={(e: KeyEvent) => {
            e.key === "ArrowRight" && onStep(1);
            e.key === "ArrowLeft" && onStep(-1);
          }}
        >
          {items.map((item, i) => (
            <MenuItem
              key={i}
              label={item.label}
              shortcut={item.shortcut}
              disabled={item.disabled}
              onSelect={() => onSelect(position, i + 1)}
            />
          ))}
        </View>
      </Overlay>
    </View>
  );
}

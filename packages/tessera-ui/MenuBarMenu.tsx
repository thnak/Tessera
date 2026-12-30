// SPDX-License-Identifier: MIT

// `MenuBarMenu`, one title of a `MenuBar` (MenuBar.tsx) and its popup. It is presentational: the
// bar owns which menu is open and passes `open` down; the title asks for a change with
// `onOpen(position)` (0 closes) and `onStep(delta)`. The popup is the `Menu` popup: an `<Overlay>`
// (ADR-081) anchored to the title, a vertical roving `menu` of `MenuItem`s with typeahead, closed by
// an activation, Escape, Tab, F10, Alt or a press outside. A row with
// `items` opens a submenu of them (one level). ArrowDown, Enter and Space open on the first row,
// ArrowUp on the last; `focusRequest` moves focus to the title when it changes. In a right-to-left
// page the Left and Right arrows trade places. Parts: `tmenubar-title`,
// `tmenubar-title-open`, and Menu's `tmenu-popup`/`tmenu-item` (menu.css).

import { KeyEvent, useEffect, useRef, useState } from "tessera";
import { MenuBarRow } from "./MenuBarRow";
import type { MenuBarSubCommand } from "./MenuBarRow";
export type MenuBarCommand = {
  label: string;
  shortcut: string;
  disabled: boolean;
  items?: MenuBarSubCommand[];
};

export type MenuBarMenuProps = {
  label: string;
  items: MenuBarCommand[];
  position: int;
  open: boolean;
  anyOpen: boolean;
  onOpen: (position: int) => void;
  onStep: (delta: int) => void;
  onSelect: (menu: int, item: int) => void;
  onSelectSub: (menu: int, item: int, sub: int) => void;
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
  onSelectSub,
}: MenuBarMenuProps) {
  const titleRef = useRef<View>(null);
  const [fromEnd, setFromEnd] = useState<bool>(false);
  // The overlay moves focus to the first row; ArrowUp moves on to the last once it has.
  const [entered, setEntered] = useState<bool>(false);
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
      onClick={() => {
        setFromEnd(false);
        setEntered(false);
        onOpen(open ? 0 : position);
      }}
      onPointerEnter={() => {
        anyOpen && !open && setFromEnd(false);
        anyOpen && !open && onOpen(position);
      }}
      onKeyDown={(e: KeyEvent) => {
        const up = e.target === e.currentTarget && e.key === "ArrowUp";
        const down = e.target === e.currentTarget && e.key === "ArrowDown";
        (up || down) && setFromEnd(up);
        (up || down) && setEntered(false);
        (up || down) && onOpen(position);
      }}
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
          onFocus={() => setEntered(true)}
          onClick={() => onOpen(0)}
          onKeyDown={(e: KeyEvent) => {
            const next = e.rtl ? e.key === "ArrowLeft" : e.key === "ArrowRight";
            const previous = e.rtl ? e.key === "ArrowRight" : e.key === "ArrowLeft";
            (next || previous) && setFromEnd(false);
            next && onStep(1);
            previous && onStep(-1);
            (e.key === "Tab" || e.key === "F10" || e.key === "Alt") && onOpen(0);
          }}
        >
          {items.map((item, i) => (
            <MenuBarRow
              key={i}
              label={item.label}
              shortcut={item.shortcut}
              disabled={item.disabled}
              items={item.items ?? []}
              takeFocus={open &&
                fromEnd &&
                entered &&
                !item.disabled &&
                items.slice(i + 1).filter((later) => !later.disabled).length === 0}
              menuOpen={open}
              onExit={(step: int) => {
                step === 0 && titleRef.focus();
                step === 0 && onOpen(0);
                step !== 0 && onStep(step);
              }}
              onSelect={() => onSelect(position, i + 1)}
              onSelectSub={(sub: int) => {
                onSelectSub(position, i + 1, sub);
                titleRef.focus();
                onOpen(0);
              }}
            />
          ))}
        </View>
      </Overlay>
    </View>
  );
}

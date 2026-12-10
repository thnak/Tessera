// SPDX-License-Identifier: MIT

// `MoreMenu`, the overflow ("...") action menu (docs/specs/components/MoreMenu.md): a compact trigger
// that opens a popup of `MenuItem`s for the secondary actions of a row or a card. It is `Menu`
// (Menu.tsx) with a fixed ellipsis trigger text, so the popup, roving focus, typeahead, dismissal and
// parts are Menu's (`menu.css`). `label` is the accessible name of both the trigger and the popup and
// defaults to "More actions", because the visible glyph alone names nothing.
//
// Accessibility: a `button` named by `label` with `aria-expanded`; the popup is a `menu`.

import { Children, KeyEvent, useRef, useState } from "tessera";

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
  const [open, setOpen] = useState<bool>(false);
  const triggerRef = useRef<View>(null);
  return (
    <View className={`tmenu ${open ? "tmenu-open" : "tmenu-closed"} ${disabled ? "tmenu-disabled" : "tmenu-enabled"}`}>
      <View
        ref={triggerRef}
        role="button"
        tabIndex={0}
        aria-label={label}
        aria-expanded={open ? "true" : "false"}
        aria-haspopup="menu"
        aria-disabled={disabled}
        className="tmenu-trigger"
        onClick={() => !disabled && setOpen(!open)}
        onKeyDown={(e: KeyEvent) => e.key === "ArrowDown" && !disabled && setOpen(true)}
      >
        <Text className="tmenu-trigger-label">{"..."}</Text>
        <Text className="tmenu-chevron" aria-hidden={true}>v</Text>
      </View>
      <Overlay
        open={open && !disabled}
        anchor={triggerRef}
        layer="overlay"
        side="bottom"
        align={align}
        gap={4}
        focus="content"
        id="menu"
        onDismiss={() => setOpen(false)}
      >
        <View
          role="menu"
          aria-label={label}
          focusGroup="vertical"
          typeahead
          className="tmenu-popup"
          onClick={() => setOpen(false)}
        >
          {children}
        </View>
      </Overlay>
    </View>
  );
}

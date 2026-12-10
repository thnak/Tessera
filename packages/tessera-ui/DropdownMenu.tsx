// SPDX-License-Identifier: MIT

// `DropdownMenu`, the catalogue name of the action menu button (docs/specs/components/DropdownMenu.md).
// The behavior is `Menu` (Menu.tsx, docs/specs/components/Menu.md, ADR-081): a trigger that opens a
// non-modal popup of `MenuItem`s, grouped by `MenuGroup` and split by `MenuSeparator`, all written in
// the Children slot. This component is a thin alias so the catalogue name and the shipped name both
// resolve; it adds no state and no markup of its own, so the parts are `Menu`'s (`tmenu`,
// `tmenu-trigger`, `tmenu-popup`, ..., from `menu.css`) and a theme styles one set.
//
// Accessibility: the trigger is a `button` named by `label` with `aria-expanded`; the popup is a
// `menu`; the items are `menuitem`s (see Menu).

import { Children, KeyEvent, useRef, useState } from "tessera";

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
        <Text className="tmenu-trigger-label">{triggerLabel !== "" ? triggerLabel : label}</Text>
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

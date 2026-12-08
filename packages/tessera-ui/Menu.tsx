// SPDX-License-Identifier: MIT

// `Menu`, the action menu button of the Instrument library (docs/specs/components/Menu.md, ADR-081):
// a trigger that opens a popup of `MenuItem`s (MenuItem.tsx), optionally grouped by `MenuGroup`
// (MenuGroup.tsx) and split by `MenuSeparator` (MenuSeparator.tsx), all written in the Children slot.
// The popup is one declarative `<Overlay>` on the overlay layer, anchored to the trigger the
// component owns (overlay-lowering.md, "Library components own their trigger"), non-modal: the host
// moves focus into it on open, returns focus to the trigger on close, and dismisses it on Escape, an
// outside press and a window blur (`onDismiss` writes the state back).
//
// Behavior: a click, or ArrowDown on the trigger, opens the menu; a second click closes it. The popup is
// a `focusGroup="vertical"` with `typeahead`: one tab stop, Up and Down rove (disabled items are
// skipped, the engine wraps), Home and End jump, a printable key moves to the next item whose label
// starts with it. An activation closes the menu: a slot child cannot read its Menu (no context,
// component-model-v1.md section 1), so the close is the popup's own `onClick`, which the activation
// reaches by bubbling after the item's `onSelect` has run. Enter and Space on a focused item arrive
// as that same click (the engine activates a `menuitem` from the keyboard); a key handler on the
// popup would never run, because a generated key binding fires on the focused node only.
// A disabled item and a submenu item stop their click (`e.stopPropagation()`, ADR-098), so it never
// reaches the popup and the menu stays open. `align` (`start` default, `center`, `end`) is a prop
// handed to `<Overlay>` as an expression. Known limits (spec section 9): choosing an entry of a
// submenu closes the submenu only, and arrows wrap.
//
// Accessibility: the trigger is a `button` named by `label` with `aria-expanded`; the popup is a
// `menu` named by `label`. Parts: `tmenu`, `tmenu-trigger`, `tmenu-trigger-label`, `tmenu-chevron`,
// `tmenu-popup`, from `menu.css`.

import { Children, KeyEvent, useRef, useState } from "tessera";

export type MenuProps = {
  label: string;
  triggerLabel?: string;
  disabled?: boolean;
  align?: string;
  children: Children;
};

export function Menu({
  label,
  triggerLabel = "",
  disabled = false,
  align = "start",
  children,
}: MenuProps) {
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

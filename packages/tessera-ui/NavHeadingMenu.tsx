// SPDX-License-Identifier: MIT

// `NavHeadingMenu`, a headed menu of navigation destinations of the Instrument library (ADR-064
// item 3, family Navigation, docs/specs/components/NavHeadingMenu.md): a heading-styled trigger
// (`heading`) that opens a panel of `NavHeadingMenuItem`s (NavHeadingMenuItem.tsx), each with an
// optional icon, a label and a one-line description. It is the Menu pattern (Menu.tsx) for places,
// not actions: one declarative `<Overlay>` on the overlay layer anchored to the trigger the
// component owns, non-modal (the host moves focus in on open, restores it on close and dismisses on
// Escape, a press outside and a window blur).
//
// Behavior: a click, or ArrowDown on the trigger, opens it; a second click closes it. The panel is a
// `focusGroup="vertical"` with `typeahead`; an activation closes it through the panel's own
// `onClick` (an item's click bubbles to it, see Menu.tsx for why a slot child cannot close its
// parent). `align` (`start` default, `center`, `end`) is a prop handed to `<Overlay>` as an
// expression.
// Parts: `tnhm`, `tnhm-trigger`, `tnhm-heading`, `tnhm-chevron` and `tnhm-panel`, from
// `nav-heading-menu.css`.
//
// Accessibility: the trigger is a `button` named by `heading` with `aria-expanded`; the panel is a
// `menu` named by `heading`.

import { Children, KeyEvent, useRef, useState } from "tessera";

export type NavHeadingMenuProps = {
  heading: string;
  disabled?: boolean;
  align?: string;
  children: Children;
};

export function NavHeadingMenu({
  heading,
  disabled = false,
  align = "start",
  children,
}: NavHeadingMenuProps) {
  const [open, setOpen] = useState<bool>(false);
  const triggerRef = useRef<View>(null);
  return (
    <View className={`tnhm ${open ? "tnhm-open" : "tnhm-closed"} ${disabled ? "tnhm-disabled" : "tnhm-enabled"}`}>
      <View
        ref={triggerRef}
        role="button"
        tabIndex={0}
        aria-label={heading}
        aria-expanded={open ? "true" : "false"}
        aria-haspopup="menu"
        aria-disabled={disabled}
        className="tnhm-trigger"
        onClick={() => !disabled && setOpen(!open)}
        onKeyDown={(e: KeyEvent) => e.key === "ArrowDown" && !disabled && setOpen(true)}
      >
        <Text className="tnhm-heading">{heading}</Text>
        <Text className="tnhm-chevron" aria-hidden={true}>v</Text>
      </View>
      <Overlay
        open={open && !disabled}
        anchor={triggerRef}
        layer="overlay"
        side="bottom"
        align={align}
        gap={4}
        focus="content"
        id="navheadingmenu"
        onDismiss={() => setOpen(false)}
      >
        <View
          role="menu"
          aria-label={heading}
          focusGroup="vertical"
          typeahead
          className="tnhm-panel"
          onClick={() => setOpen(false)}
        >
          {children}
        </View>
      </Overlay>
    </View>
  );
}

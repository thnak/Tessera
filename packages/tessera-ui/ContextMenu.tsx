// SPDX-License-Identifier: MIT

// `ContextMenu`, the app-menu form of the context menu (docs/specs/components/ContextMenu.md,
// issue #1327): the trigger area is the `trigger` named slot wrapped by this component; a
// context-menu gesture on it -- secondary press, Shift+F10, the Menu key, or a touch
// long-press -- opens a Menu popup at the pointer (or at the focused node for the keyboard
// path, `keyboard: true` in the event). It calls `preventDefault` on the gesture, so the
// default text menu never shows: the app menu replaces it. Item activation, dismissal, focus
// return and roving all follow Menu's (FR3), because the popup is the same one -- this
// component owns only the open state and the point it opens at.
//
// Accessibility: the popup is a `menu` named by `label`; the trigger area is not focusable by
// itself -- the keyboard gesture acts on the focused element inside it (the gesture still lands
// here by bubbling to the wrapper's `onContextMenu`). Parts are Menu's (`tmenu-popup`,
// `tmenu-item`, ... from `menu.css`); a theme styles one popup implementation.
//
// The point handed to `anchorPoint` is `e.sceneX`/`e.sceneY`, the request in scene (window
// logical px) coordinates -- not `e.x`/`e.y`, which a generated handler receives already mapped
// into the wrapper's box space and which would misplace the popup wherever the trigger area is
// not at the window origin (a scrolled rail, a transformed subtree). For a keyboard request the
// router puts the scene point at the focused node's world-bounds centre. `anchorPoint` (ADR-081
// decision 3, issue #1327) places the popup's anchor rect there, flipping and shifting inside the
// viewport rather than following layout or scroll -- the anchor rect is zero-size at the point,
// so `side="bottom"` puts the popup below the click exactly as a trigger-anchored Menu puts it
// below its trigger.

import type { ReactNode } from "react";
import { Children, ContextMenuEvent, useState } from "tessera";

export type ContextMenuProps = {
  label: string;
  disabled?: boolean;
  trigger: ReactNode;
  children: Children;
};

export function ContextMenu({ label, disabled = false, trigger, children }: ContextMenuProps) {
  const [open, setOpen] = useState<bool>(false);
  const [pointX, setPointX] = useState<double>(0);
  const [pointY, setPointY] = useState<double>(0);
  return (
    <View
      aria-label={label}
      aria-disabled={disabled}
      onContextMenu={(e: ContextMenuEvent) => {
        !disabled && e.preventDefault();
        !disabled && setPointX(e.sceneX);
        !disabled && setPointY(e.sceneY);
        !disabled && setOpen(true);
      }}
    >
      <Overlay
        open={open && !disabled}
        anchorPoint={{ x: pointX, y: pointY }}
        layer="overlay"
        side="bottom"
        align="start"
        gap={4}
        focus="content"
        id="context-menu"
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
      {trigger}
    </View>
  );
}

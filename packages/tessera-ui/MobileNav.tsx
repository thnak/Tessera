// SPDX-License-Identifier: MIT

// `MobileNav`, the slide-in navigation drawer of the Instrument library (ADR-064 item 3, family
// Navigation, docs/specs/components/MobileNav.md): a toggle button (the hamburger) and, when open, a
// drawer against the start edge of the window in the modal layer, holding a header (the `title` and
// a close button) and the navigation content in the Children slot (`SidebarItem`s, `NavIcon`s or
// any controls). It is one declarative `<Overlay layer="modal">` with no anchor, so the window
// anchor places it on the start edge; the OverlayHost adds the scrim, the inert background, the
// focus trap and the focus restore, and Escape or a press on the scrim dismisses it.
//
// The component owns its toggle (a ref cannot be passed as a prop and a component has one Slot).
// State is uncontrolled by default (it starts closed); with `controlled` the caller owns it: the
// drawer shows `open` and only reports the request through `onToggle`, which also fires when
// uncontrolled and when the host dismisses. An activation inside the content closes the drawer: a
// slot child cannot read its MobileNav (no context), so the close is the content's own `onClick`,
// which an item's activation reaches by bubbling (the same technique as Menu.tsx).
// Parts: `tmnav`, `tmnav-toggle`, `tmnav-open`/`tmnav-closed`, `tmnav-drawer`, `tmnav-header`,
// `tmnav-title`, `tmnav-close` and `tmnav-content`, from `mobile-nav.css`.
//
// Accessibility: the toggle is a `button` named by `toggleLabel` with `aria-expanded` and
// `aria-haspopup="dialog"`; the drawer is a `dialog` named by `label` and its content a
// `navigation` landmark.

import { Children, useState } from "tessera";
import { Icon } from "./Icon";

export type MobileNavProps = {
  label: string;
  toggleLabel?: string;
  closeLabel?: string;
  title?: string;
  open?: boolean;
  controlled?: boolean;
  onToggle?: () => void;
  children: Children;
};

export function MobileNav({
  label,
  toggleLabel = "Open menu",
  closeLabel = "Close menu",
  title = "",
  open = false,
  controlled = false,
  onToggle,
  children,
}: MobileNavProps) {
  const [own, setOwn] = useState<bool>(false);
  const current = controlled ? open : own;
  return (
    <View className={`tmnav ${current ? "tmnav-open" : "tmnav-closed"}`}>
      <View
        role="button"
        tabIndex={0}
        aria-label={toggleLabel}
        aria-expanded={current ? "true" : "false"}
        aria-haspopup="dialog"
        className="tmnav-toggle"
        onClick={() => {
          onToggle && onToggle();
          setOwn(!own);
        }}
      >
        <Icon name="tabler:menu-2" />
      </View>
      <Overlay
        open={current}
        layer="modal"
        side="start"
        align="start"
        focus="content"
        dismissOnEscape={true}
        dismissOnOutside={true}
        id="mobilenav"
        onDismiss={() => {
          onToggle && onToggle();
          setOwn(false);
        }}
      >
        <View role="dialog" aria-label={label} className="tmnav-drawer">
          <View className="tmnav-header">
            {title !== "" && (
              <View role="heading" aria-level={2} className="tmnav-title">
                <Text>{title}</Text>
              </View>
            )}
            <View
              role="button"
              tabIndex={0}
              aria-label={closeLabel}
              className="tmnav-close"
              onClick={() => {
                onToggle && onToggle();
                setOwn(false);
              }}
            >
              <Icon name="tabler:x" />
            </View>
          </View>
          <View
            role="navigation"
            aria-label={`${label} links`}
            className="tmnav-content"
            onClick={() => {
              onToggle && onToggle();
              setOwn(false);
            }}
          >
            {children}
          </View>
        </View>
      </Overlay>
    </View>
  );
}

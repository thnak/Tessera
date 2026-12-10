// SPDX-License-Identifier: MIT

// `Drawer`, the edge panel of the Instrument library (ADR-064 tier 6, ADR-081,
// docs/specs/components/Drawer.md): a titled panel that slides in from the start or end window edge
// over the page. It is one declarative `<Overlay layer="modal">` against the window edge (no anchor),
// so the host adds the scrim, makes the base inert, traps focus and restores it on close.
//
// Controlled: `open` is the only input that opens or closes; Escape, a press on the scrim (when
// `dismissOnOutside`, default true) and the close button call `onClose`, where the caller sets its
// state to false. `side` is `start` or `end` (default `end`), `size` is `sm`, `md` or `lg` (a width
// tier). `side` and the dismissal flags are expressions read when the drawer opens (ADR-100).
// Parts: `tdrw-root`, `tdrw`, `tdrw-<size>`, `tdrw-start`/`tdrw-end`, `tdrw-header`, `tdrw-title`,
// `tdrw-close` and `tdrw-body`, from `drawer.css`.

import { Children } from "tessera";

export type DrawerProps = {
  open: boolean;
  title: string;
  side?: string;
  size?: string;
  dismissOnEscape?: boolean;
  dismissOnOutside?: boolean;
  closeLabel?: string;
  onClose?: () => void;
  children: Children;
};

export function Drawer({
  open,
  title,
  side = "end",
  size = "md",
  dismissOnEscape = true,
  dismissOnOutside = true,
  closeLabel = "Close",
  onClose,
  children,
}: DrawerProps) {
  return (
    <View className="tdrw-root">
      <Overlay
        open={open}
        layer="modal"
        side={side}
        align="center"
        focus="content"
        dismissOnEscape={dismissOnEscape}
        dismissOnOutside={dismissOnOutside}
        id="drawer"
        onDismiss={() => {
          onClose && onClose();
        }}
      >
        <View role="region" aria-label={title} className={`tdrw tdrw-${size} tdrw-${side}`}>
          <View className="tdrw-header">
            <View role="heading" aria-level={2} className="tdrw-title"><Text>{title}</Text></View>
            {closeLabel !== "" && (
              <View
                role="button"
                tabIndex={0}
                aria-label={closeLabel}
                className="tdrw-close"
                onClick={() => {
                  onClose && onClose();
                }}
              >
                <Text>×</Text>
              </View>
            )}
          </View>
          <View className="tdrw-body">{children}</View>
        </View>
      </Overlay>
    </View>
  );
}

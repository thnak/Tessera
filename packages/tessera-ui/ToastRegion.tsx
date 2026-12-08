// SPDX-License-Identifier: MIT

// `ToastRegion`, the stack of toasts at the top edge of the window (docs/specs/components/Toast.md). One
// `<Overlay layer="toast" side="top">` holds a column of `ToastCard`s (ToastCard.tsx) in the
// Children slot, newest where the caller writes it. `open` is true while at least one card is
// rendered (the caller passes `a || b`); each card is conditional on its own flag, so adding or
// removing one never reorders the others. `ToastRegionBottom` is the same stack at the bottom edge (an `Overlay` side is a literal and a component has one `{children}` slot, so the edge cannot be a prop).
// The layer never takes focus and announces polite; the library owns no queue (Toast.md FR8). The
// group is named by `label`. Parts: `ttr`, `ttr-top`, from `toast.css`.

import { Children } from "tessera";

export type ToastRegionProps = { open: boolean; label?: string; children: Children };

export function ToastRegion({ open, label = "Notifications", children }: ToastRegionProps) {
  return (
    <View className="ttst-host">
      <Overlay open={open} layer="toast" side="top" align="center" gap={16} id="toast-region">
        <View role="group" aria-label={label} className="ttr ttr-top">
          {children}
        </View>
      </Overlay>
    </View>
  );
}

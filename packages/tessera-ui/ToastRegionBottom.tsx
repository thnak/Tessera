// SPDX-License-Identifier: MIT

// `ToastRegionBottom`, the stack of toasts at the bottom edge of the window (docs/specs/components/Toast.md). One
// `<Overlay layer="toast" side="bottom">` holds a column of `ToastCard`s (ToastCard.tsx) in the
// Children slot, newest where the caller writes it. `open` is true while at least one card is
// rendered (the caller passes `a || b`); each card is conditional on its own flag, so adding or
// removing one never reorders the others. `ToastRegion` is the same stack at the top edge.
// The layer never takes focus and announces polite; the library owns no queue (Toast.md FR8). The
// group is named by `label`. Parts: `ttr`, `ttr-bottom`, from `toast.css`.

import { Children } from "tessera";

export type ToastRegionBottomProps = { open: boolean; label?: string; children: Children };

export function ToastRegionBottom({ open, label = "Notifications", children }: ToastRegionBottomProps) {
  return (
    <View className="ttst-host">
      <Overlay open={open} layer="toast" side="bottom" align="center" gap={16} id="toast-region">
        <View role="group" aria-label={label} className="ttr ttr-bottom">
          {children}
        </View>
      </Overlay>
    </View>
  );
}

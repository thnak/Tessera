// SPDX-License-Identifier: MIT

// `Toast`, one transient status message of the Instrument library (ADR-064 tier 6,
// docs/specs/components/Toast.md) opened in the toast layer of the overlay host with the declarative
// `<Overlay layer="toast">` of ADR-081. Controlled: the toast is up while `open` is true and the
// caller sets it to false in `onDismiss(reason)` (1 timeout, 2 close, 3 host). The card, its
// timer, pause on hover, variants and action are `ToastCard` (ToastCard.tsx); this component only
// chooses the edge: `placement` is `top` (default) or `bottom`, centred on the window. The layer
// never takes focus, never dismisses what is below it and announces the content politely.
//
// Several toasts at once: each `Toast` is its own entry in the layer and the layer does not stack
// entries of one placement, so two open `Toast`s overlap. Use `ToastRegion` (ToastRegion.tsx) for a
// stack. The library owns no queue (Toast.md FR8): the application decides what is open.
// Part: `ttst-host` (draws nothing), the rest are `ToastCard`'s.

import { ToastCard } from "./ToastCard";

export type ToastProps = {
  open: boolean;
  title: string;
  description?: string;
  variant?: string;
  placement?: string;
  duration?: float;
  actionLabel?: string;
  onAction?: () => void;
  closable?: boolean;
  closeLabel?: string;
  onDismiss: (reason: int) => void;
};

export function Toast({
  open,
  title,
  description = "",
  variant = "info",
  placement = "top",
  duration = 5.0,
  actionLabel = "",
  onAction,
  closable = true,
  closeLabel = "Dismiss",
  onDismiss,
}: ToastProps) {
  return (
    <View className="ttst-host">
      <Overlay
        open={open && placement !== "bottom"}
        layer="toast"
        side="top"
        align="center"
        gap={16}
        id="toast-top"
        onDismiss={() => onDismiss(3)}
      >
        <ToastCard
          title={title}
            description={description}
            variant={variant}
            duration={duration}
            actionLabel={actionLabel}
            onAction={onAction}
            closable={closable}
            closeLabel={closeLabel}
            onDismiss={onDismiss}
        />
      </Overlay>
      <Overlay
        open={open && placement === "bottom"}
        layer="toast"
        side="bottom"
        align="center"
        gap={16}
        id="toast-bottom"
        onDismiss={() => onDismiss(3)}
      >
        <ToastCard
          title={title}
            description={description}
            variant={variant}
            duration={duration}
            actionLabel={actionLabel}
            onAction={onAction}
            closable={closable}
            closeLabel={closeLabel}
            onDismiss={onDismiss}
        />
      </Overlay>
    </View>
  );
}

// SPDX-License-Identifier: MIT

// `AlertDialog`, the acknowledgement surface of the Instrument library (ADR-064 tier 6, ADR-081,
// docs/specs/components/AlertDialog.md; issue #1248): a modal box that asks a question or reports a
// consequence and closes only through a named action, the usual "Delete this notebook?" confirm.
// It is one declarative `<Overlay layer="modal">` like `Dialog` (Dialog.tsx), so the window's
// OverlayHost adds the scrim, the inert background, the focus trap and the focus restore.
//
// Controlled: `open` is the only input that opens or closes; `onAcknowledge` and `onCancel` run
// when the matching action is pressed and the caller sets its state to false. There is no close
// button and no outside dismissal. Escape and Back count as Cancel when `cancelLabel` is set and are
// consumed (they close nothing) when it is empty. `variant` is `info`, `warning` (default) or
// `danger`; `danger` also draws the acknowledge action in the danger look. The inner box carries
// `role="alertdialog"` and the title as its name, inside the host's modal root.
//
// Initial focus: the host focuses the first focusable node, and the acknowledge action must be it
// (spec AR4), so the footer lists the acknowledge action first and `tald-footer` reverses the row,
// which draws Cancel on the left and the acknowledge action on the right. Parts: `tald-root`,
// `tald`, `tald-<variant>`, `tald-title`, `tald-description`, `tald-body` and `tald-footer`, from
// `alertdialog.css`.

import { Children, useId } from "tessera";
import { Button } from "./Button";

export type AlertDialogProps = {
  open: boolean;
  title: string;
  description?: string;
  variant?: string;
  acknowledgeLabel: string;
  cancelLabel?: string;
  onAcknowledge: () => void;
  onCancel?: () => void;
  children: Children;
};

export function AlertDialog({
  open,
  title,
  description = "",
  variant = "warning",
  acknowledgeLabel,
  cancelLabel = "",
  onAcknowledge,
  onCancel,
  children,
}: AlertDialogProps) {
  const descriptionId = useId();
  return (
    <View className="tald-root">
      <Overlay
        open={open}
        layer="modal"
        side="center"
        align="center"
        focus="content"
        dismissOnEscape={cancelLabel !== ""}
        dismissOnOutside={false}
        id="alertdialog"
        onDismiss={() => {
          onCancel && onCancel();
        }}
      >
        <View
          role="alertdialog"
          aria-label={title}
          aria-describedby={descriptionId}
          className={`tald tald-${variant}`}
        >
          <View role="heading" aria-level={2} className="tald-title"><Text>{title}</Text></View>
          {description !== "" && (
            <Text id={descriptionId} className="tald-description">{description}</Text>
          )}
          <View className="tald-body">{children}</View>
          <View className="tald-footer">
            <Button
              label={acknowledgeLabel}
              variant={variant === "danger" ? "destructive" : "primary"}
              onPress={() => {
                onAcknowledge();
              }}
            >
              <Text>{acknowledgeLabel}</Text>
            </Button>
            {cancelLabel !== "" && (
              <Button
                label={cancelLabel}
                variant="secondary"
                onPress={() => {
                  onCancel && onCancel();
                }}
              >
                <Text>{cancelLabel}</Text>
              </Button>
            )}
          </View>
        </View>
      </Overlay>
    </View>
  );
}

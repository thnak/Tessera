// SPDX-License-Identifier: MIT

// `Dialog`, the modal surface of the Instrument library (ADR-064 tier 6, ADR-081,
// docs/specs/components/Dialog.md): a titled box with an optional description, the Children slot for
// the body and up to two action buttons, drawn in the modal layer. It is one declarative
// `<Overlay layer="modal">` over the component's own subtree, so state and handlers stay the
// caller's; the window's OverlayHost adds the scrim, the inert background, the focus trap and the
// focus restore.
//
// Controlled: `open` is the only input that opens or closes. Escape and Back make the host dismiss
// and call `onClose`, where the caller sets its state to false. The close button (`closeLabel`, an
// empty string hides it) and the action buttons call `onClose`, `onSecondary` and `onPrimary`.
// `size` is `sm`, `md` or `lg` (a width tier). `flush` (default false): the body bleeds to the box
// edges, for a leading DialogHeroHeader media band; header, description and footer keep their inset.
//
// Dismissal (ADR-100): `dismissOnEscape` (default true) and `dismissOnOutside` (default false, the
// modal layer's own default) are props handed to `<Overlay>` as expressions, so an alert dialog that
// only its buttons may close sets both false. The footer is two action props, not a slot, because a
// component has one Slot.
// Parts: `tdlg-root`, `tdlg`, `tdlg-<size>`, `tdlg-flush`, `tdlg-header`, `tdlg-title`, `tdlg-close`,
// `tdlg-description`, `tdlg-body` and `tdlg-footer`, from `dialog.css`.

import { Children, useId } from "tessera";
import { Button } from "./Button";

export type DialogProps = {
  open: boolean;
  title: string;
  description?: string;
  size?: string;
  flush?: boolean;
  dismissOnEscape?: boolean;
  dismissOnOutside?: boolean;
  closeLabel?: string;
  primaryLabel?: string;
  secondaryLabel?: string;
  onClose?: () => void;
  onPrimary?: () => void;
  onSecondary?: () => void;
  children: Children;
};

export function Dialog({
  open,
  title,
  description = "",
  size = "md",
  flush = false,
  dismissOnEscape = true,
  dismissOnOutside = false,
  closeLabel = "Close",
  primaryLabel = "",
  secondaryLabel = "",
  onClose,
  onPrimary,
  onSecondary,
  children,
}: DialogProps) {
  const descriptionId = useId();
  return (
    <View className="tdlg-root">
      <Overlay
        open={open}
        layer="modal"
        side="center"
        align="center"
        focus="content"
        dismissOnEscape={dismissOnEscape}
        dismissOnOutside={dismissOnOutside}
        id="dialog"
        onDismiss={() => {
          onClose && onClose();
        }}
      >
        <View
          role="region"
          aria-label={title}
          aria-describedby={descriptionId}
          className={`tdlg tdlg-${size} ${flush ? "tdlg-flush" : ""}`}
        >
          <View className="tdlg-header">
            <View role="heading" aria-level={2} className="tdlg-title"><Text>{title}</Text></View>
            {closeLabel !== "" && (
              <View
                role="button"
                tabIndex={0}
                aria-label={closeLabel}
                className="tdlg-close"
                onClick={() => {
                  onClose && onClose();
                }}
              >
                <Text>×</Text>
              </View>
            )}
          </View>
          {description !== "" && (
            <Text id={descriptionId} className="tdlg-description">{description}</Text>
          )}
          <View className="tdlg-body">{children}</View>
          {(primaryLabel !== "" || secondaryLabel !== "") && (
            <View className="tdlg-footer">
              {secondaryLabel !== "" && (
                <Button
                  label={secondaryLabel}
                  variant="secondary"
                  onPress={() => {
                    onSecondary && onSecondary();
                  }}
                >
                  <Text>{secondaryLabel}</Text>
                </Button>
              )}
              {primaryLabel !== "" && (
                <Button
                  label={primaryLabel}
                  onPress={() => {
                    onPrimary && onPrimary();
                  }}
                >
                  <Text>{primaryLabel}</Text>
                </Button>
              )}
            </View>
          )}
        </View>
      </Overlay>
    </View>
  );
}

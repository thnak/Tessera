// SPDX-License-Identifier: MIT

// `BottomSheet`, the touch-first sheet of the Instrument library (ADR-064 tier 6, ADR-081,
// docs/specs/components/BottomSheet.md): a panel that rises from the bottom window edge, with a
// drag handle, over a scrim. It is one declarative `<Overlay layer="modal" side="bottom">` against
// the window edge, so the host adds the scrim, the inert background, the focus trap and the restore.
//
// Controlled: `open` is the only input that opens or closes; Escape, Back and a press on the scrim
// (`dismissOnOutside`, default true) call `onClose`. `label` names the sheet region. The handle is a
// visual affordance and a focusable button named `handleLabel` (an empty string hides it) that
// closes the sheet; drag-to-dismiss is a gesture the engine has no TSX hook for yet (spec section 9).
// `size` is `auto`, `half` or `tall` (a height tier). The flags are expressions read at open (ADR-100).
// Parts: `tbsh-root`, `tbsh`, `tbsh-<size>`, `tbsh-handle`, `tbsh-handle-bar` and `tbsh-content`,
// from `bottomsheet.css`.

import { Children } from "tessera";

export type BottomSheetProps = {
  open: boolean;
  label: string;
  size?: string;
  dismissOnEscape?: boolean;
  dismissOnOutside?: boolean;
  handleLabel?: string;
  onClose?: () => void;
  children: Children;
};

export function BottomSheet({
  open,
  label,
  size = "auto",
  dismissOnEscape = true,
  dismissOnOutside = true,
  handleLabel = "Close sheet",
  onClose,
  children,
}: BottomSheetProps) {
  return (
    <View className="tbsh-root">
      <Overlay
        open={open}
        layer="modal"
        side="bottom"
        align="center"
        focus="content"
        dismissOnEscape={dismissOnEscape}
        dismissOnOutside={dismissOnOutside}
        id="bottomsheet"
        onDismiss={() => {
          onClose && onClose();
        }}
      >
        <View role="region" aria-label={label} className={`tbsh tbsh-${size}`}>
          {handleLabel !== "" && (
            <View
              role="button"
              tabIndex={0}
              aria-label={handleLabel}
              className="tbsh-handle"
              onClick={() => {
                onClose && onClose();
              }}
            >
              <View className="tbsh-handle-bar" />
            </View>
          )}
          <View className="tbsh-content">{children}</View>
        </View>
      </Overlay>
    </View>
  );
}

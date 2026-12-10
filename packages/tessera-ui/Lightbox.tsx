// SPDX-License-Identifier: MIT

// `Lightbox`, the full-window media viewer of the Instrument library (ADR-064 tier 6, ADR-081,
// docs/specs/components/Lightbox.md): one item of a set shown large over a dark scrim, with a close
// button, previous and next buttons, a caption and an "n / total" counter. It is one declarative
// `<Overlay layer="modal" side="center">`, so the host adds the scrim, the inert background, the
// focus trap and the restore.
//
// Controlled: `open` is the only input that opens or closes; Escape, Back, a press on the scrim
// (`dismissOnOutside`, default true) and the close button call `onClose`. The caller owns the position:
// `index` is 1-based of `count`; the previous and next buttons and the ArrowLeft and ArrowRight keys
// call `onPrev` and `onNext`, and a button is not drawn at its end of the set (no wrap-around). The
// media is the Children slot (an `Image` or any element): the caller passes the current item.
// Parts: `tlbx-root`, `tlbx`, `tlbx-close`, `tlbx-stage`, `tlbx-prev`, `tlbx-next`, `tlbx-media`,
// `tlbx-footer`, `tlbx-caption` and `tlbx-counter`, from `lightbox.css`.

import { Children, KeyEvent } from "tessera";

export type LightboxProps = {
  open: boolean;
  label: string;
  index?: int;
  count?: int;
  caption?: string;
  dismissOnEscape?: boolean;
  dismissOnOutside?: boolean;
  closeLabel?: string;
  prevLabel?: string;
  nextLabel?: string;
  onClose?: () => void;
  onPrev?: () => void;
  onNext?: () => void;
  children: Children;
};

export function Lightbox({
  open,
  label,
  index = 1,
  count = 1,
  caption = "",
  dismissOnEscape = true,
  dismissOnOutside = true,
  closeLabel = "Close",
  prevLabel = "Previous",
  nextLabel = "Next",
  onClose,
  onPrev,
  onNext,
  children,
}: LightboxProps) {
  return (
    <View className="tlbx-root">
      <Overlay
        open={open}
        layer="modal"
        side="center"
        align="center"
        focus="content"
        dismissOnEscape={dismissOnEscape}
        dismissOnOutside={dismissOnOutside}
        id="lightbox"
        onDismiss={() => {
          onClose && onClose();
        }}
      >
        <View
          role="region"
          aria-label={label}
          className="tlbx"
          onKeyDown={(e: KeyEvent) => {
            e.key === "ArrowLeft" && index > 1 && onPrev && onPrev();
            e.key === "ArrowRight" && index < count && onNext && onNext();
          }}
        >
          <View
            role="button"
            tabIndex={0}
            aria-label={closeLabel}
            className="tlbx-close"
            onClick={() => {
              onClose && onClose();
            }}
          >
            <Text>×</Text>
          </View>
          <View className="tlbx-stage">
            {index > 1 && (
              <View
                role="button"
                tabIndex={0}
                aria-label={prevLabel}
                className="tlbx-prev"
                onClick={() => {
                  onPrev && onPrev();
                }}
              >
                <Text>‹</Text>
              </View>
            )}
            <View className="tlbx-media">{children}</View>
            {index < count && (
              <View
                role="button"
                tabIndex={0}
                aria-label={nextLabel}
                className="tlbx-next"
                onClick={() => {
                  onNext && onNext();
                }}
              >
                <Text>›</Text>
              </View>
            )}
          </View>
          <View className="tlbx-footer">
            {caption !== "" && <Text className="tlbx-caption">{caption}</Text>}
            {count > 1 && (
              <View role="status" aria-live="polite" className="tlbx-counter">
                <Text>{`${index} / ${count}`}</Text>
              </View>
            )}
          </View>
        </View>
      </Overlay>
    </View>
  );
}

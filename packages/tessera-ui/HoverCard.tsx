// SPDX-License-Identifier: MIT

// `HoverCard`, the rich hover preview of the Instrument library (ADR-064 tier 6, ADR-081,
// docs/specs/components/HoverCard.md): a trigger that shows a card beside it while the pointer is
// over the trigger or the card, or while the trigger has keyboard focus. It is one declarative
// `<Overlay layer="overlay" anchor={trigger} focus="none">`: unlike a Tooltip the card takes pointer
// hits (it can hold an action), and unlike a Popover it never takes focus, so it is supplementary
// and never the only way to reach its content.
//
// The HoverCard owns its trigger (ADR-081 decision 4): a focusable `View` named `triggerLabel`.
// `children` is the card body; `actionLabel` adds one action button that calls `onAction` (empty
// draws none). `side` (default `bottom`) and `align` (default `start`) are expressions read when the
// card opens (ADR-100). V1 has no timer in TSX, so there is no open delay; the stylesheet fades the
// card in after `--motion-normal` and reduced motion shows it at once.
// Parts: `thc`, `thc-trigger`, `thc-card`, `thc-body`, `thc-actions` and `thc-action`, from
// `hovercard.css`.

import { Children, useId, useRef, useState } from "tessera";

export type HoverCardProps = {
  triggerLabel: string;
  side?: string;
  align?: string;
  actionLabel?: string;
  onAction?: () => void;
  children: Children;
};

export function HoverCard({
  triggerLabel,
  side = "bottom",
  align = "start",
  actionLabel = "",
  onAction,
  children,
}: HoverCardProps) {
  const [shown, setShown] = useState<bool>(false);
  const trigger = useRef<View>(null);
  const cardId = useId();
  return (
    <View className={`thc ${shown ? "thc-open" : "thc-closed"}`}>
      <View
        ref={trigger}
        role="button"
        tabIndex={0}
        aria-label={triggerLabel}
        aria-describedby={cardId}
        aria-expanded={shown ? "true" : "false"}
        className="thc-trigger"
        onPointerEnter={() => setShown(true)}
        onPointerLeave={() => setShown(false)}
        onFocus={() => setShown(true)}
        onBlur={() => setShown(false)}
      >
        <Text>{triggerLabel}</Text>
      </View>
      <Overlay
        open={shown}
        anchor={trigger}
        layer="overlay"
        side={side}
        align={align}
        gap={6}
        focus="none"
        id="hovercard"
        onDismiss={() => setShown(false)}
      >
        <View
          role="group"
          id={cardId}
          aria-label={triggerLabel}
          className="thc-card"
          onPointerEnter={() => setShown(true)}
          onPointerLeave={() => setShown(false)}
        >
          <View className="thc-body">{children}</View>
          {actionLabel !== "" && (
            <View className="thc-actions">
              <View
                role="button"
                tabIndex={0}
                aria-label={actionLabel}
                className="thc-action"
                onClick={() => {
                  onAction && onAction();
                }}
              >
                <Text>{actionLabel}</Text>
              </View>
            </View>
          )}
        </View>
      </Overlay>
    </View>
  );
}

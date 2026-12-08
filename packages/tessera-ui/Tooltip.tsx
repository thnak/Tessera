// SPDX-License-Identifier: MIT

// `Tooltip`, the transient hint of the Instrument library (ADR-064 tier 6, ADR-081,
// docs/specs/components/Tooltip.md): the Children slot is the trigger, `text` is the hint. While the
// pointer is over the trigger the hint shows above it in the tooltip layer
// (`<Overlay layer="tooltip" anchor={trigger} focus="none">`); the layer never takes focus or hits.
// The trigger carries `aria-describedby` pointing at the hint (`role="tooltip"`), so the hint is a
// description, never the only source of the control's name.
//
// `delay` is `fast`, `normal` (default) or `slow`. V1 has no timer in TSX, so the delay is the
// stylesheet's: the hint mounts at once and fades in after `--motion-fast`, `--motion-normal` or
// `--motion-slow` (an animation delay), staying transparent until then; reduced motion shows it
// at once. Escape dismisses it (the host's dismissal calls `onDismiss`).
//
// `side` (`top` default, `bottom`, `start`, `end`; ADR-098) is a prop handed to `<Overlay>` as an
// expression, read when the hint opens.
// JSX-subset limit (the spec records it): `onFocus`/`onBlur` are delivered to a focusable node only
// and do not bubble from a descendant, so keyboard focus on a wrapped control does not show the hint
// (hover only); ADR-098 did not change focus delivery.
// Parts: `ttip-root`, `ttip-trigger`, `ttip` and `ttip-<delay>`, from `tooltip.css`.

import { Children, useId, useRef, useState } from "tessera";

export type TooltipProps = { text: string; delay?: string; side?: string; children: Children };

export function Tooltip({ text, delay = "normal", side = "top", children }: TooltipProps) {
  const [shown, setShown] = useState<bool>(false);
  const trigger = useRef<View>(null);
  const hintId = useId();
  return (
    <View className="ttip-root">
      <View
        ref={trigger}
        aria-describedby={hintId}
        className="ttip-trigger"
        onPointerEnter={() => setShown(true)}
        onPointerLeave={() => setShown(false)}
      >
        {children}
      </View>
      <Overlay
        open={shown}
        anchor={trigger}
        layer="tooltip"
        side={side}
        align="center"
        gap={6}
        focus="none"
        id="tooltip"
        onDismiss={() => setShown(false)}
      >
        <View role="tooltip" id={hintId} className={`ttip ttip-${delay}`}><Text>{text}</Text></View>
      </Overlay>
    </View>
  );
}

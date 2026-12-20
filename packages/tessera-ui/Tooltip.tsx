// SPDX-License-Identifier: MIT

// `Tooltip`, the transient hint of the Instrument library (ADR-064 tier 6, ADR-081,
// docs/specs/components/Tooltip.md): the Children slot is the trigger, `text` is the hint. While the
// pointer is over the trigger, or while a wrapped control holds keyboard focus, the hint shows above
// it in the tooltip layer (`<Overlay layer="tooltip" anchor={trigger} focus="none">`); the layer
// never takes focus or hits. Hover and focus are independent booleans and the hint is shown while
// either holds, so the pointer leaving while focused (or focus leaving while hovered) does not hide
// it under the other. The trigger carries `aria-describedby` pointing at the hint (`role="tooltip"`),
// so the hint is a description, never the only source of the control's name.
//
// Hover intent (issue #1890, docs/specs/use-menu-aim-v1.md): `useMenuAim` bridges the trigger and
// the hint with the same triangle as HoverCard, so leaving the trigger toward the hint keeps the
// hint up; the tooltip layer still takes no hits, so the geometry uses the hint box, never a hover
// target. Focus stays independent: a leave clears hover only, never focus.
//
// `delay` is `fast`, `normal` (default) or `slow`. V1 has no timer in TSX, so the delay is the
// stylesheet's: the hint mounts at once and fades in after `--motion-fast`, `--motion-normal` or
// `--motion-slow` (an animation delay), staying transparent until then; reduced motion shows it
// at once. Escape dismisses it (the host's dismissal calls `onDismiss`, which clears both).
//
// `side` (`top` default, `bottom`, `start`, `end`; ADR-100) is a prop handed to `<Overlay>` as an
// expression, read when the hint opens.
// Parts: `ttip-root`, `ttip-trigger`, `ttip` and `ttip-<delay>`, from `tooltip.css`.

import { Children, useEffect, useId, useMenuAim, useRef, useState } from "tessera";

export type TooltipProps = { text: string; delay?: string; side?: string; children: Children };

export function Tooltip({ text, delay = "normal", side = "top", children }: TooltipProps) {
  const [hovered, setHovered] = useState<bool>(false);
  const [focused, setFocused] = useState<bool>(false);
  const shown = hovered || focused;
  const trigger = useRef<View>(null);
  const hint = useRef<View>(null);
  const hintId = useId();
  const aim = useMenuAim(trigger, hint, { active: hovered || focused, idleMs: 150 });
  useEffect(() => {
    if (aim.leaving) {
      setHovered(false);
    }
  }, [aim.leaving]);
  return (
    <View className="ttip-root">
      <View
        ref={trigger}
        aria-describedby={hintId}
        className="ttip-trigger"
        onPointerEnter={() => setHovered(true)}
        onFocus={() => setFocused(true)}
        onBlur={() => setFocused(false)}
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
        onDismiss={() => {
          setHovered(false);
          setFocused(false);
        }}
      >
        <View ref={hint} role="tooltip" id={hintId} className={`ttip ttip-${delay}`}>
          <Text>{text}</Text>
        </View>
      </Overlay>
    </View>
  );
}

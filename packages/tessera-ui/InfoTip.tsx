// SPDX-License-Identifier: MIT

// `InfoTip`, the small "what is this" help of the Instrument library (ADR-064 item 3, family Feedback
// and Status, docs/specs/components/InfoTip.md): an info icon button that opens a short help surface
// next to it. It is one declarative `<Overlay layer="overlay" anchor={trigger}>` over the
// component's own subtree; the host tracks the anchor, dismisses on Escape or a press outside (a
// press on the trigger itself dismisses nothing, so the trigger toggles cleanly) and leaves focus on
// the trigger (`focus="none"`: the help is read, not operated).
//
// The component owns its trigger (ADR-081 decision 4). State is uncontrolled by default (it starts
// closed); with `controlled` the caller owns it and the InfoTip only reports the request through
// `onToggle`, which also fires when uncontrolled and when the host dismisses. `text` is the help
// copy and `title` an optional bold first line. `side` (`top`, `bottom` default, `start`, `end`) and
// `align` are handed to `<Overlay>` as expressions, read when the surface opens.
// Parts: `tinf`, `tinf-trigger`, `tinf-open`/`tinf-closed`, `tinf-surface`, `tinf-title` and
// `tinf-text`, from `info-tip.css`.
//
// Accessibility: the trigger is a `button` named by `label` with `aria-expanded` and
// `aria-describedby` pointing at the surface; the surface is a `region` named by `label`.

import { useId, useRef, useState } from "tessera";
import { Icon } from "./Icon";

export type InfoTipProps = {
  label: string;
  text: string;
  title?: string;
  open?: boolean;
  controlled?: boolean;
  side?: string;
  align?: string;
  onToggle?: () => void;
};

export function InfoTip({
  label,
  text,
  title = "",
  open = false,
  controlled = false,
  side = "bottom",
  align = "center",
  onToggle,
}: InfoTipProps) {
  const [own, setOwn] = useState<bool>(false);
  const trigger = useRef<View>(null);
  const surfaceId = useId();
  const current = controlled ? open : own;
  return (
    <View className={`tinf ${current ? "tinf-open" : "tinf-closed"}`}>
      <View
        ref={trigger}
        role="button"
        tabIndex={0}
        aria-label={label}
        aria-expanded={current ? "true" : "false"}
        aria-describedby={surfaceId}
        className="tinf-trigger"
        onClick={() => {
          onToggle && onToggle();
          setOwn(!own);
        }}
      >
        <Icon name="tabler:info-circle" size="sm" />
      </View>
      <Overlay
        open={current}
        anchor={trigger}
        layer="overlay"
        side={side}
        align={align}
        gap={6}
        focus="none"
        id="infotip"
        onDismiss={() => {
          onToggle && onToggle();
          setOwn(false);
        }}
      >
        <View role="region" aria-label={label} id={surfaceId} className="tinf-surface">
          {title !== "" && <Text className="tinf-title">{title}</Text>}
          <Text className="tinf-text">{text}</Text>
        </View>
      </Overlay>
    </View>
  );
}

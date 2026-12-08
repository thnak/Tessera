// SPDX-License-Identifier: MIT

// `Popover`, the anchored panel of the Instrument library (ADR-064 tier 6, ADR-081,
// docs/specs/components/Popover.md): a trigger button that opens a panel next to it in the overlay
// layer. It is one declarative `<Overlay layer="overlay" anchor={trigger}>` over the component's own
// subtree; the host tracks the anchor through layout, scroll and resize, moves focus into the panel
// on open, returns it on close and dismisses on Escape or a press outside (a press on the trigger
// itself dismisses nothing, so the trigger toggles cleanly).
//
// The Popover owns its trigger (ADR-081 decision 4): a `View` named `triggerLabel`, because a ref
// cannot be passed as a prop and a component has one Slot (the panel body is `children`). State is
// uncontrolled by default (it starts closed); with `controlled` the caller owns it: the Popover shows
// `open` and only reports the request through `onToggle`, which also fires when uncontrolled and when
// the host dismisses. `showArrow` draws a small pointer on the panel edge that faces the trigger.
//
// JSX-subset limits (the spec records each): `side`, `align` and `gap` of `<Overlay>` are literals,
// so there is no `placement` prop and the panel sits below the trigger, start-aligned.
// Parts: `tpop`, `tpop-trigger`, `tpop-open`/`tpop-closed`, `tpop-panel` and `tpop-arrow`, from
// `popover.css`.

import { Children, useRef, useState } from "tessera";

export type PopoverProps = {
  label: string;
  triggerLabel: string;
  open?: boolean;
  controlled?: boolean;
  showArrow?: boolean;
  onToggle?: () => void;
  children: Children;
};

export function Popover({
  label,
  triggerLabel,
  open = false,
  controlled = false,
  showArrow = false,
  onToggle,
  children,
}: PopoverProps) {
  const [own, setOwn] = useState<bool>(false);
  const trigger = useRef<View>(null);
  const current = controlled ? open : own;
  return (
    <View className={`tpop ${current ? "tpop-open" : "tpop-closed"}`}>
      <View
        ref={trigger}
        role="button"
        tabIndex={0}
        aria-label={triggerLabel}
        aria-expanded={current ? "true" : "false"}
        className="tpop-trigger"
        onClick={() => {
          onToggle && onToggle();
          setOwn(!own);
        }}
      >
        <Text>{triggerLabel}</Text>
      </View>
      <Overlay
        open={current}
        anchor={trigger}
        layer="overlay"
        side="bottom"
        align="start"
        gap={6}
        focus="content"
        id="popover"
        onDismiss={() => {
          onToggle && onToggle();
          setOwn(false);
        }}
      >
        <View role="dialog" aria-label={label} className="tpop-panel">
          {showArrow && <View className="tpop-arrow" />}
          {children}
        </View>
      </Overlay>
    </View>
  );
}

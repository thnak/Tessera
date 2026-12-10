// SPDX-License-Identifier: MIT

// `ClickableCard`, a Card whose whole surface is one action (docs/specs/components/ClickableCard.md,
// catalogue container.md). `Card` is layout and carries no role; this is the pressable sibling: a
// focusable `button` named by `label` holding arbitrary children, for a tile that opens a detail. It
// uses the `usePressFeedback` behavior like `Button` (press state is the engine's, none is held
// here). A nested interactive control inside the children is the caller's mistake: the card is
// already a button. Parts: `tcc`, `tcc-content`, from `card-action.css`.
//
// Accessibility: `button` role, `aria-label`, `aria-disabled`; Enter, Space and a click activate;
// a disabled card never calls `onPress`.

import { Children, useRef, usePressFeedback } from "tessera";

export type ClickableCardProps = {
  label: string;
  onPress: () => void;
  disabled?: boolean;
  children: Children;
};

export function ClickableCard({ label, onPress, disabled = false, children }: ClickableCardProps) {
  const surface = useRef<View>(null);
  const press = usePressFeedback(surface, { disabled: disabled });
  return (
    <View
      ref={surface}
      role="button"
      tabIndex={0}
      aria-label={label}
      aria-disabled={disabled}
      className={`tcc ${disabled ? "tcc-disabled" : press.pressed ? "tcc-pressed" : "tcc-idle"}`}
      onClick={() => !disabled && onPress()}
    >
      <View className="tcc-content">{children}</View>
    </View>
  );
}

// SPDX-License-Identifier: MIT

// `ToggleButton`, the tier-3 pressed-state button (ADR-064 item 3,
// docs/specs/components/ToggleButton.md): a `button` that stays down when it is on — bold, mute,
// a layout mode. It is the Button look with a toggle contract, so it shares `button.css` and adds
// one class (`tbtn-on`). Uncontrolled by default like `Switch` and `Checkbox`.
//
// Accessibility: a focusable `button` named by `label` that reports `aria-pressed="true"` or
// `"false"` (the WAI-ARIA toggle-button pattern); a click, Space and Enter toggle it. A disabled
// toggle reports `aria-disabled`, never changes and never fires `onChange`.

import { Children, useState } from "tessera";

export type ToggleButtonProps = {
  label: string;
  // The controlled state: true is pressed.
  pressed?: boolean;
  // The uncontrolled seed; used unless `controlled` is set.
  defaultPressed?: boolean;
  controlled?: boolean;
  onChange?: (pressed: bool) => void;
  variant?: string;
  size?: string;
  disabled?: boolean;
  children: Children;
};

export function ToggleButton({
  label,
  pressed = false,
  defaultPressed = false,
  controlled = false,
  onChange,
  variant = "secondary",
  size = "md",
  disabled = false,
  children,
}: ToggleButtonProps) {
  const [own, setOwn] = useState<boolean>(defaultPressed);
  const on = controlled ? pressed : own;
  return (
    <View
      role="button"
      tabIndex={0}
      aria-label={label}
      aria-pressed={on}
      aria-disabled={disabled}
      className={`tbtn tbtn-${variant} tbtn-${size} ${disabled ? "tbtn-disabled" : on ? "tbtn-on" : "tbtn-idle"}`}
      onClick={() => {
        !disabled && onChange(!on);
        !disabled && setOwn(!on);
      }}
    >
      {children}
    </View>
  );
}

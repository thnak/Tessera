// SPDX-License-Identifier: MIT

// `Switch`, the styled on/off control of the Instrument library (issue #240, stage 1, ADR-047). It
// is uncontrolled by default: the state starts at `defaultChecked` and flips on every activation.
// With `controlled` the caller owns it: the Switch shows `checked` and the caller flips it in
// `onToggle` or `onChange(checked: bool)` (a scalar callback prop, component-model-v1.md section 3,
// #1069); both are also called when uncontrolled, `onChange` with the next state (#1048). The look
// is `switch.css`: a track and a thumb, parts `tsw-track`, `tsw-thumb` and `tsw-label`, theme
// tokens only.
//
// Accessibility: a focusable `switch` named by `label` that reports `aria-checked` ("true" or
// "false") and `aria-disabled`. A pointer click, Space and Enter toggle it: the runtime
// synthesizes the keyboard click for a focusable `switch` (issue #1035). A disabled Switch never
// calls `onToggle` or `onChange`.

import { Children, useState } from "tessera";

export type SwitchProps = {
  label: string;
  checked?: boolean;
  defaultChecked?: boolean;
  controlled?: boolean;
  onToggle?: () => void;
  onChange?: (checked: bool) => void;
  disabled?: boolean;
  children: Children;
};

export function Switch({
  label,
  checked = false,
  defaultChecked = false,
  controlled = false,
  onToggle,
  onChange,
  disabled = false,
  children,
}: SwitchProps) {
  const [own, setOwn] = useState<boolean>(defaultChecked);
  const on = controlled ? checked : own;
  return (
    <View
      role="switch"
      tabIndex={0}
      aria-label={label}
      aria-checked={on ? "true" : "false"}
      aria-disabled={disabled}
      className={`tsw ${on ? "tsw-on" : "tsw-off"} ${disabled ? "tsw-disabled" : "tsw-enabled"}`}
      onClick={() => {
        !disabled && onToggle();
        !disabled && onChange(!on);
        !disabled && setOwn(!on);
      }}
    >
      <View className="tsw-track"><View className="tsw-thumb"></View></View>
      <View className="tsw-label">{children}</View>
    </View>
  );
}

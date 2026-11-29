// SPDX-License-Identifier: MIT

// `Checkbox`, the styled boolean choice of the Instrument library (issue #240, stage 1, ADR-047).
// Uncontrolled by default like `Switch` (`defaultChecked`, `controlled`, `onToggle`, `onChange(checked:
// bool)`, #1048): with `controlled` the caller owns `checked`. `indeterminate` shows the mixed state a parent "select all" needs; it wins over `checked` for the accessible state
// and the mark. Parts: `tchk-box`, `tchk-mark` (the library check icon), `tchk-bar` (the mixed
// mark) and `tchk-label`, from `checkbox.css`.
//
// Accessibility: a focusable `checkbox` named by `label` with `aria-checked` "true", "false" or
// "mixed", and `aria-disabled`. A pointer click and Space toggle it (Enter does not, as on the web); the keyboard click is
// synthesized by the runtime for a focusable `checkbox` (issue #1035).

import { Children, useState } from "tessera";
import { Icon } from "./Icon";

export type CheckboxProps = {
  label: string;
  checked?: boolean;
  defaultChecked?: boolean;
  controlled?: boolean;
  indeterminate?: boolean;
  onToggle?: () => void;
  onChange?: (checked: bool) => void;
  disabled?: boolean;
  children: Children;
};

export function Checkbox({
  label,
  checked = false,
  defaultChecked = false,
  controlled = false,
  indeterminate = false,
  onToggle,
  onChange,
  disabled = false,
  children,
}: CheckboxProps) {
  const [own, setOwn] = useState<boolean>(defaultChecked);
  const on = controlled ? checked : own;
  return (
    <View
      role="checkbox"
      tabIndex={0}
      aria-label={label}
      aria-checked={indeterminate ? "mixed" : on ? "true" : "false"}
      aria-disabled={disabled}
      className={`tchk ${indeterminate ? "tchk-mixed" : on ? "tchk-on" : "tchk-off"} ${disabled ? "tchk-disabled" : "tchk-enabled"}`}
      onClick={() => {
        !disabled && onToggle();
        !disabled && onChange(!on);
        !disabled && setOwn(!on);
      }}
    >
      <View className="tchk-box">
        {on && !indeterminate && (
          <View className="tchk-mark"><Icon name="tabler:check" size="md" /></View>
        )}
        {indeterminate && <View className="tchk-bar"></View>}
      </View>
      <View className="tchk-label">{children}</View>
    </View>
  );
}

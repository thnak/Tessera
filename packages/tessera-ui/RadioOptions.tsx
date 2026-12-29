// SPDX-License-Identifier: MIT

// `RadioOptions`, the group-owned form of `RadioGroup` (issue #1166, ADR-047): a `radiogroup` that
// renders one `Radio` (Radio.tsx) per entry of `options` and owns the selection, so a caller needs
// no state of its own. `RadioGroup` stays the slot form for a caller that keeps the value and
// styles each Radio itself; a `Radio` in a slot cannot read its group (component-model-v1.md section
// 1: no context), which is why this form builds the Radios inside the group. Each Radio's `onSelect`
// reads the list template's index (#1196), so no per-option index prop is needed.
//
// The value is the option's own text, so options are non-empty and unique; "" selects none.
// Uncontrolled by default: the selection starts at `defaultValue`. With `controlled` the caller owns
// it: the group shows `value` and reports the next text through `onChange(value: string)`;
// `onChange` also fires when uncontrolled, and only when the selection changes. `disabled`
// disables every option. Parts and look are `radio.css` (`trg`, `trad`); the group is a
// `focusGroup="both"`, one Tab stop, arrows rove and select, like `RadioGroup`.

import { useState } from "tessera";
import { Radio } from "./Radio";

export type RadioOptionsProps = {
  label: string;
  options?: string[];
  defaultValue?: string;
  value?: string;
  controlled?: boolean;
  disabled?: boolean;
  onChange?: (value: string) => void;
};

export function RadioOptions({
  label,
  options = [],
  defaultValue = "",
  value = "",
  controlled = false,
  disabled = false,
  onChange,
}: RadioOptionsProps) {
  const [own, setOwn] = useState<string>(defaultValue);
  const current = controlled ? value : own;
  return (
    <View role="radiogroup" aria-label={label} focusGroup="both" className="trg">
      {options.map((option, i) => (
        <Radio
          key={i}
          label={option}
          selected={option === current}
          disabled={disabled}
          onSelect={() => {
            if (option !== current) {
              onChange(option);
            }
            setOwn(option);
          }}
        >
          <Text>{option}</Text>
        </Radio>
      ))}
    </View>
  );
}

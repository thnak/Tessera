// SPDX-License-Identifier: MIT

// `RadioOptions`, the group-owned form of `RadioGroup` (issue #1166, ADR-047): a `radiogroup` that
// renders one `RadioOption` (RadioOption.tsx, the `Radio` look) per entry of `options` and owns
// the selection, so a caller needs no state of its own. `RadioGroup` stays the slot form for a caller that keeps the value and
// styles each Radio itself; a `Radio` in a slot cannot read its group (component-model-v1.md section
// 1: no context), which is why this form builds the Radios inside the group.
//
// The value is the 1-based position in `options` (0 selects none, the HTML default; a negative
// prop default is not a literal), an `int`, because a string payload is not a scalar callback in V1
// (#1091). Uncontrolled by default: the selection starts at `defaultValue`. With `controlled` the
// caller owns it: the group shows `value` and reports the next position through `onChange(value: int)`; `onChange` also fires when uncontrolled. `disabled`
// disables every option. Parts and look are `radio.css` (`trg`, `trad`); the group is a
// `focusGroup="both"`, one Tab stop, arrows rove and select, like `RadioGroup`.

import { useState } from "tessera";
import { RadioOption } from "./RadioOption";

export type RadioOptionsProps = {
  label: string;
  options?: string[];
  defaultValue?: int;
  value?: int;
  controlled?: boolean;
  disabled?: boolean;
  onChange?: (value: int) => void;
};

export function RadioOptions({
  label,
  options = [],
  defaultValue = 0,
  value = 0,
  controlled = false,
  disabled = false,
  onChange,
}: RadioOptionsProps) {
  const [own, setOwn] = useState<int>(defaultValue);
  const current = controlled ? value : own;
  return (
    <View role="radiogroup" aria-label={label} focusGroup="both" className="trg">
      {options.map((option, i) => (
        <RadioOption
          key={i}
          label={option}
          selected={i + 1 === current}
          disabled={disabled}
          index={i + 1}
          onPick={(v: int) => {
            onChange(v);
            setOwn(v);
          }}
        ></RadioOption>
      ))}
    </View>
  );
}

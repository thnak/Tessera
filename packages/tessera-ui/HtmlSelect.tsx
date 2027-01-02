// SPDX-License-Identifier: MIT

// `HtmlSelect`, what `<select>` with `<option>` children lowers onto (html-aliases.md section 3.8,
// #1132): the library `Select` addressed by the option's string value instead of its 1-based
// position. `values` and `options` (the labels) and `optionDisabled` are parallel lists. As in HTML,
// an uncontrolled one with no matching `defaultValue` shows the first option, and a controlled
// `value` that names no option shows none.

import { useState } from "tessera";
import { Select } from "./Select";

export type HtmlSelectProps = {
  label: string;
  options?: string[];
  values?: string[];
  optionDisabled?: boolean[];
  value?: string;
  defaultValue?: string;
  controlled?: boolean;
  disabled?: boolean;
  onChange?: (value: string) => void;
};

export function HtmlSelect({
  label,
  options = [],
  values = [],
  optionDisabled = [],
  value = "",
  defaultValue = "",
  controlled = false,
  disabled = false,
  onChange,
}: HtmlSelectProps) {
  const [own, setOwn] = useState<string>(defaultValue);
  const wanted = controlled ? value : own;
  const found = values.findIndex((v) => v === wanted);
  const position = found >= 0 ? found + 1 : !controlled && length(values) > 0 ? 1 : 0;
  const locked = optionDisabled.map((off, i) => (off ? i + 1 : 0)).filter((p) => p > 0);
  return (
    <Select
      label={label}
      hideLabel={true}
      options={options}
      disabledOptions={locked}
      controlled={true}
      value={position}
      disabled={disabled}
      onChange={(i: int) => {
        onChange(values[i - 1]);
        setOwn(values[i - 1]);
      }}
    />
  );
}

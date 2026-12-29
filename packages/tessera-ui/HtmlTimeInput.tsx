// SPDX-License-Identifier: MIT

// `HtmlTimeInput`, what `input type="time"` lowers onto (html-aliases.md section 3.8, #1133): the
// library `TimePicker` speaking HTML's `"HH:MM"` or `"HH:MM:SS"` strings (`""` is no time). `step` is
// in seconds as in HTML: a multiple of 60 is a minute step, any other value shows the seconds.

import { useState } from "tessera";
import { TimePicker } from "./TimePicker";

export type HtmlTimeInputProps = {
  label: string;
  value?: string;
  defaultValue?: string;
  controlled?: boolean;
  min?: string;
  max?: string;
  step?: int;
  disabled?: boolean;
  onChange?: (value: string) => void;
};

export function HtmlTimeInput({
  label,
  value = "",
  defaultValue = "",
  controlled = false,
  min = "",
  max = "",
  step = 60,
  disabled = false,
  onChange,
}: HtmlTimeInputProps) {
  const [own, setOwn] = useState<string>(defaultValue);
  const seconds = step - 60 * toInt(floor(step / 60)) !== 0;
  const text: string = controlled ? value : own;
  const keyHm = parseIntOr(`${text.slice(0, 2)}${text.slice(3, 5)}`, -1);
  const keyS = length(text) === 8 ? parseIntOr(text.slice(6, 8), 0) : 0;
  const key = keyHm < 0 ||
    (length(text) !== 5 && length(text) !== 8) ? 999999 : seconds ? keyHm * 100 + keyS : keyHm;
  const lowHm = parseIntOr(`${min.slice(0, 2)}${min.slice(3, 5)}`, -1);
  const lowS = length(min) === 8 ? parseIntOr(min.slice(6, 8), 0) : 0;
  const low = lowHm < 0 ||
    (length(min) !== 5 && length(min) !== 8) ? 0 : seconds ? lowHm * 100 + lowS : lowHm;
  const highHm = parseIntOr(`${max.slice(0, 2)}${max.slice(3, 5)}`, -1);
  const highS = length(max) === 8 ? parseIntOr(max.slice(6, 8), 0) : 0;
  const high = highHm < 0 ||
    (length(max) !== 5 && length(max) !== 8) ? 0 : seconds ? highHm * 100 + highS : highHm;
  return (
    <TimePicker
      label={label}
      controlled={true}
      value={key}
      min={low}
      max={high}
      seconds={seconds}
      step={seconds ? 1 : Math.min(30, Math.max(1, toInt(floor(step / 60))))}
      secondStep={seconds ? Math.min(30, Math.max(1, step)) : 1}
      disabled={disabled}
      onChange={(k: int) => {
        const clock = seconds ? toInt(floor(k / 100)) : k;
        const h = toInt(floor(clock / 100));
        const m = clock - 100 * h;
        const s = seconds ? k - 100 * clock : 0;
        const next = `${h < 10 ? "0" : ""}${h}:${m < 10 ? "0" : ""}${m}${seconds ? ":" : ""}${seconds && s < 10 ? "0" : ""}${seconds ? `${s}` : ""}`;
        onChange(next);
        setOwn(next);
      }}
    />
  );
}

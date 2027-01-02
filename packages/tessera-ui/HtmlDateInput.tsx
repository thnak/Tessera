// SPDX-License-Identifier: MIT

// `HtmlDateInput`, what `input type="date"` lowers onto (html-aliases.md section 3.8, #1133): the
// library `DatePicker` speaking HTML's `"yyyy-mm-dd"` strings (`""` is no date) instead of its
// `yyyymmdd` keys. A string that is not of that form reads as no date. The calendar opens on the
// month of the app clock's date (UTC) when there is no value.

import { useNow, useState } from "tessera";
import { DatePicker } from "./DatePicker";

export type HtmlDateInputProps = {
  label: string;
  value?: string;
  defaultValue?: string;
  controlled?: boolean;
  min?: string;
  max?: string;
  disabled?: boolean;
  onChange?: (value: string) => void;
};

export function HtmlDateInput({
  label,
  value = "",
  defaultValue = "",
  controlled = false,
  min = "",
  max = "",
  disabled = false,
  onChange,
}: HtmlDateInputProps) {
  const [own, setOwn] = useState<string>(defaultValue);
  const now = useNow(0);
  // Civil date from the days since 1970-01-01 (the reverse of Timestamp.tsx's sum).
  const z = toInt(floor(now / 86400000.0)) + 719468;
  const era = toInt(floor(z / 146097));
  const doe = z - era * 146097;
  const yoe = toInt(
    floor(
      (
        doe - toInt(floor(doe / 1460)) + toInt(floor(doe / 36524)) - toInt(floor(doe / 146096))
      ) / 365
    )
  );
  const doy = doe - (365 * yoe + toInt(floor(yoe / 4)) - toInt(floor(yoe / 100)));
  const mp = toInt(floor((5 * doy + 2) / 153));
  const month = mp < 10 ? mp + 3 : mp - 9;
  const year = yoe + era * 400 + (month <= 2 ? 1 : 0);
  const today = year * 10000 + month * 100 + doy - toInt(floor((153 * mp + 2) / 5)) + 1;
  const text: string = controlled ? value : own;
  const key = length(text) === 10 ? parseIntOr(
    `${text.slice(0, 4)}${text.slice(5, 7)}${text.slice(8, 10)}`,
    0
  ) : 0;
  const low = length(min) === 10 ? parseIntOr(
    `${min.slice(0, 4)}${min.slice(5, 7)}${min.slice(8, 10)}`,
    0
  ) : 0;
  const high = length(max) === 10 ? parseIntOr(
    `${max.slice(0, 4)}${max.slice(5, 7)}${max.slice(8, 10)}`,
    0
  ) : 0;
  return (
    <DatePicker
      label={label}
      hideLabel={true}
      controlled={true}
      value={key}
      min={low}
      max={high}
      today={today}
      clearable={true}
      disabled={disabled}
      onChange={(k: int) => {
        const y = toInt(floor(k / 10000));
        const m = toInt(floor((k - 10000 * y) / 100));
        const d = k - 10000 * y - 100 * m;
        const next = k === 0 ? "" : `${y}-${m < 10 ? "0" : ""}${m}-${d < 10 ? "0" : ""}${d}`;
        onChange(next);
        setOwn(next);
      }}
    />
  );
}

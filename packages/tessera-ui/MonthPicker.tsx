// SPDX-License-Identifier: MIT

// `MonthPicker`, a twelve-month grid with a year header of the Instrument library
// (docs/specs/components/MonthPicker.md). A month is an `int` key `yyyymm` (202612), `0` meaning none;
// it orders like the month and C++ converts it with `DateOnly::make(key / 100, key % 100, 1)`. `today`
// (also `yyyymm`) is passed in by the app (no clock in a component) and only marks the cell. The
// shown year starts at `viewYear`, else the value, `defaultValue`, `today`, else 1970. The header
// buttons move a year and stop at the year of `min`/`max` (`yyyymm`, 0 = unbounded); months outside
// the range are disabled. Month names are the `monthNames` prop (twelve unique names, English by
// default) so the component holds no locale.
//
// State: uncontrolled from `defaultValue`, or `controlled` with `value`; `onChange(key)` fires only
// when the pick changes, `onPick(key)` on every pick (a popup closes on it). `disabled` blocks
// picking and keeps the year buttons. Keyboard: the grid is a `focusGroup="both"` (one Tab stop,
// arrows rove and wrap, Home/End jump), Enter and Space pick, PageUp/PageDown change the year.
// The four rows are the `MonthPickerRow` component (one list level per template). Parts: `tmp`,
// `tmp-head`, `tmp-nav`, `tmp-title`, `tmp-grid`, plus MonthPickerRow's.

import { KeyEvent, useState } from "tessera";
import { MonthPickerRow } from "./MonthPickerRow";

export type MonthPickerProps = {
  label: string;
  value?: int;
  defaultValue?: int;
  controlled?: boolean;
  today?: int;
  viewYear?: int;
  min?: int;
  max?: int;
  monthNames?: string[];
  prevLabel?: string;
  nextLabel?: string;
  disabled?: boolean;
  onChange?: (value: int) => void;
  onPick?: (value: int) => void;
};

export function MonthPicker({
  label,
  value = 0,
  defaultValue = 0,
  controlled = false,
  today = 0,
  viewYear = 0,
  min = 0,
  max = 0,
  monthNames = [
    "January",
    "February",
    "March",
    "April",
    "May",
    "June",
    "July",
    "August",
    "September",
    "October",
    "November",
    "December",
  ],
  prevLabel = "Previous year",
  nextLabel = "Next year",
  disabled = false,
  onChange,
  onPick,
}: MonthPickerProps) {
  const seed = viewYear > 0 ? viewYear : value > 0 ? toInt(
    floor(value / 100)
  ) : defaultValue > 0 ? toInt(floor(defaultValue / 100)) : today > 0 ? toInt(
    floor(today / 100)
  ) : 1970;
  const [viewY, setViewY] = useState<int>(seed);
  const [own, setOwn] = useState<int>(defaultValue);
  const [rows, setRows] = useState<int[]>([0, 1, 2, 3]);
  const current = controlled ? value : own;
  const prevOff = min > 0 && viewY <= toInt(floor(min / 100));
  const nextOff = max > 0 && viewY >= toInt(floor(max / 100));
  return (
    <View role="group" aria-label={label} className="tmp">
      <View className="tmp-head">
        <View
          role="button"
          tabIndex={0}
          aria-label={prevLabel}
          aria-disabled={prevOff}
          className={`tmp-nav ${prevOff ? "tmp-nav-disabled" : "tmp-nav-enabled"}`}
          onClick={() => !prevOff && setViewY(viewY - 1)}
        >
          <Text aria-hidden={true}>‹</Text>
        </View>
        <View role="status" aria-live="polite" className="tmp-title"><Text>{viewY}</Text></View>
        <View
          role="button"
          tabIndex={0}
          aria-label={nextLabel}
          aria-disabled={nextOff}
          className={`tmp-nav ${nextOff ? "tmp-nav-disabled" : "tmp-nav-enabled"}`}
          onClick={() => !nextOff && setViewY(viewY + 1)}
        >
          <Text aria-hidden={true}>›</Text>
        </View>
      </View>
      <View
        role="grid"
        aria-label={label}
        focusGroup="both"
        windowing="off"
        className="tmp-grid"
        onKeyDown={(e: KeyEvent) => {
          (e.key === "PageUp" || e.key === "PageDown") && e.preventDefault();
          e.key === "PageUp" && !prevOff && setViewY(viewY - 1);
          e.key === "PageDown" && !nextOff && setViewY(viewY + 1);
        }}
      >
        {rows.map((row) => (
          <MonthPickerRow
            key={row}
            row={row}
            year={viewY}
            monthNames={monthNames}
            value={current}
            today={today}
            min={min}
            max={max}
            disabled={disabled}
            onSelect={(k: int) => {
              !disabled && k !== current && onChange(k);
              !disabled && setOwn(k);
              !disabled && onPick(k);
            }}
          />
        ))}
      </View>
    </View>
  );
}

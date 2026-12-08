// SPDX-License-Identifier: MIT

// `DatePicker`, a date field with a calendar popup of the Instrument library
// (docs/specs/components/DatePicker.md). A field-looking `button` (named by `label`, showing the
// ISO date `yyyy-mm-dd` or `placeholder`) opens a `Calendar` (Calendar.tsx) in a declarative
// `<Overlay>` (ADR-081) anchored under it: focus moves into the popup, Escape or a press outside
// closes it and focus returns to the field, picking a day closes it. The date is the same `int` key
// `yyyymmdd` (`0` = none) as Calendar's; `min`, `max`, `today`, `firstDay`, `weekdays`, `monthNames`
// pass through. Uncontrolled from `defaultValue`, or `controlled` with `value`; `onChange(key)`
// fires when the date changes. The field is not typeable (the subset cannot split a string, so a
// typed date cannot be validated into its parts); the Calendar's month shown on a later open is the
// one last visited. Parts: `tdp`, `tdp-field`, `tdp-value`, `tdp-glyph`, `tdp-pop`, from `datepicker.css`.

import { useRef, useState } from "tessera";
import { Calendar } from "./Calendar";

export type DatePickerProps = {
  label: string;
  placeholder?: string;
  value?: int;
  defaultValue?: int;
  controlled?: boolean;
  today?: int;
  min?: int;
  max?: int;
  firstDay?: int;
  weekdays?: string[];
  monthNames?: string[];
  disabled?: boolean;
  onChange?: (value: int) => void;
};

export function DatePicker({
  label,
  placeholder = "Select a date",
  value = 0,
  defaultValue = 0,
  controlled = false,
  today = 0,
  min = 0,
  max = 0,
  firstDay = 1,
  weekdays = ["Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"],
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
  disabled = false,
  onChange,
}: DatePickerProps) {
  const [open, setOpen] = useState<boolean>(false);
  const [own, setOwn] = useState<int>(defaultValue);
  const trigger = useRef<View>(null);
  const current = controlled ? value : own;
  const y = toInt(floor(current / 10000));
  const rest = current - 10000 * y;
  const m = toInt(floor(rest / 100));
  const d = rest - 100 * m;
  return (
    <View className="tdp">
      <View
        ref={trigger}
        role="button"
        tabIndex={0}
        aria-label={label}
        aria-expanded={open ? "true" : "false"}
        aria-haspopup="dialog"
        aria-disabled={disabled}
        className={`tdp-field ${disabled ? "tdp-disabled" : "tdp-enabled"} ${open ? "tdp-open" : "tdp-closed"} ${current > 0 ? "tdp-filled" : "tdp-empty"}`}
        onClick={() => !disabled && setOpen(!open)}
      >
        <Text className="tdp-value">
          {current > 0 ? `${y}-${m < 10 ? "0" : ""}${m}-${d < 10 ? "0" : ""}${d}` : placeholder}
        </Text>
        <Text aria-hidden={true} className="tdp-glyph">▾</Text>
      </View>
      <Overlay
        open={open}
        anchor={trigger}
        layer="overlay"
        side="bottom"
        align="start"
        gap={4}
        focus="content"
        id="date-picker"
        onDismiss={() => setOpen(false)}
      >
        <View role="dialog" aria-label={label} className="tdp-pop">
          <Calendar
            label={label}
            controlled={true}
            value={current}
            today={today}
            min={min}
            max={max}
            firstDay={firstDay}
            weekdays={weekdays}
            monthNames={monthNames}
            onPick={(k: int) => {
              setOwn(k);
              k !== current && onChange(k);
              setOpen(false);
            }}
          />
        </View>
      </Overlay>
    </View>
  );
}

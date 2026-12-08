// SPDX-License-Identifier: MIT

// `Calendar`, the month grid of the Instrument library (ADR-064, docs/specs/components/Calendar.md).
// A date is an `int` key `yyyymmdd` (20261208), `0` meaning none: the subset has no date type and no
// string slicing, an `int` compares and orders like the date, and the C++ side converts it with
// `tessera::time::DateOnly::make(key / 10000, key / 100 % 100, key % 100)` (the arithmetic here (no `%`: the code generator has no remainder yet, so it is floor and
// multiply) is proved against `DateOnly` by `calendar_math`). `today` is passed in by the app (there is no clock in a
// component) and only marks the cell.
//
// The first weekday is `firstDay`, 0 (Sunday) to 6 (Saturday), default 1 (Monday, ISO 8601); the
// weekday and month names are props (`weekdays`, `monthNames`, English short names by default, each
// unique) so the component holds no locale. The shown month starts at `viewDate`, else the value,
// else `today`, else 1970-01. Header buttons move a month; they stop at the month of `min`/`max`
// (`0` = unbounded) and days outside the range are disabled. Always six week rows; a row with no day
// of the month is hidden (`display: none`).
//
// State: uncontrolled from `defaultValue`, or `controlled` with `value`; the pick goes out through
// `onChange(key)` only when it changes (also when uncontrolled); `onPick(key)` fires on every pick, even of
// the current day (a popup closes on it). `disabled` blocks picking and keeps
// the month buttons. Keyboard: the grid is a `focusGroup="both"` (one Tab stop, arrows rove and wrap
// inside the month, Home/End jump to the ends), Enter and Space pick the focused day (the button's
// keyboard click), PageUp/PageDown change the month from anywhere in the grid. Parts: `tcal`,
// `tcal-head`, `tcal-nav`, `tcal-title`, `tcal-grid`, `tcal-row`, `tcal-weekday`, plus CalendarRow's and CalendarDay's.

import { KeyEvent, useState } from "tessera";
import { CalendarRow } from "./CalendarRow";

export type CalendarProps = {
  label: string;
  value?: int;
  defaultValue?: int;
  controlled?: boolean;
  today?: int;
  viewDate?: int;
  min?: int;
  max?: int;
  firstDay?: int;
  weekdays?: string[];
  monthNames?: string[];
  prevLabel?: string;
  nextLabel?: string;
  disabled?: boolean;
  onChange?: (value: int) => void;
  onPick?: (value: int) => void;
};

export function Calendar({
  label,
  value = 0,
  defaultValue = 0,
  controlled = false,
  today = 0,
  viewDate = 0,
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
  prevLabel = "Previous month",
  nextLabel = "Next month",
  disabled = false,
  onChange,
  onPick,
}: CalendarProps) {
  const seed = viewDate > 0 ? viewDate : value > 0 ? value : defaultValue > 0 ? defaultValue : today > 0 ? today : 19700101;
  const [viewY, setViewY] = useState<int>(toInt(floor(seed / 10000)));
  const [viewM, setViewM] = useState<int>(
    toInt(floor((seed - 10000 * toInt(floor(seed / 10000))) / 100))
  );
  const [own, setOwn] = useState<int>(defaultValue);
  const [rows, setRows] = useState<int[]>([0, 1, 2, 3, 4, 5]);
  const current = controlled ? value : own;
  const first = clamp(firstDay, 0, 6);
  const y4 = viewY - 4 * toInt(floor(viewY / 4));
  const y100 = viewY - 100 * toInt(floor(viewY / 100));
  const y400 = viewY - 400 * toInt(floor(viewY / 400));
  const leap = (y4 === 0 && y100 !== 0) || y400 === 0;
  const dim = viewM === 2 ? (leap ? 29 : 28) : viewM === 4 ||
    viewM === 6 ||
    viewM === 9 ||
    viewM === 11 ? 30 : 31;
  const zm = viewM < 3 ? viewM + 12 : viewM;
  const zy = viewM < 3 ? viewY - 1 : viewY;
  const zj = toInt(floor(zy / 100));
  const zk = zy - 100 * zj;
  const zs = 1 + toInt(floor(13 * (zm + 1) / 5)) + zk + toInt(floor(zk / 4)) + toInt(
    floor(zj / 4)
  ) + 5 * zj;
  const zh = zs - 7 * toInt(floor(zs / 7));
  const dow = zh + 6 - 7 * toInt(floor((zh + 6) / 7));
  const lead = dow - first + 7 - 7 * toInt(floor((dow - first + 7) / 7));
  const ym = viewY * 100 + viewM;
  const prevOff = min > 0 && ym <= toInt(floor(min / 100));
  const nextOff = max > 0 && ym >= toInt(floor(max / 100));
  return (
    <View role="group" aria-label={label} className="tcal">
      <View className="tcal-head">
        <View
          role="button"
          tabIndex={0}
          aria-label={prevLabel}
          aria-disabled={prevOff}
          className={`tcal-nav ${prevOff ? "tcal-nav-disabled" : "tcal-nav-enabled"}`}
          onClick={() => {
            !prevOff && setViewY(viewM === 1 ? viewY - 1 : viewY);
            !prevOff && setViewM(viewM === 1 ? 12 : viewM - 1);
          }}
        >
          <Text aria-hidden={true}>‹</Text>
        </View>
        <View role="status" aria-live="polite" className="tcal-title">
          {monthNames.slice(viewM - 1, viewM).map((name) => (
            <Text key={name} className="tcal-month">{name}</Text>
          ))}
          <Text className="tcal-year">{viewY}</Text>
        </View>
        <View
          role="button"
          tabIndex={0}
          aria-label={nextLabel}
          aria-disabled={nextOff}
          className={`tcal-nav ${nextOff ? "tcal-nav-disabled" : "tcal-nav-enabled"}`}
          onClick={() => {
            !nextOff && setViewY(viewM === 12 ? viewY + 1 : viewY);
            !nextOff && setViewM(viewM === 12 ? 1 : viewM + 1);
          }}
        >
          <Text aria-hidden={true}>›</Text>
        </View>
      </View>
      <View
        role="grid"
        aria-label={label}
        focusGroup="both"
        windowing="off"
        className="tcal-grid"
        onKeyDown={(e: KeyEvent) => {
          e.key === "PageUp" && !prevOff && setViewY(viewM === 1 ? viewY - 1 : viewY);
          e.key === "PageUp" && !prevOff && setViewM(viewM === 1 ? 12 : viewM - 1);
          e.key === "PageDown" && !nextOff && setViewY(viewM === 12 ? viewY + 1 : viewY);
          e.key === "PageDown" && !nextOff && setViewM(viewM === 12 ? 1 : viewM + 1);
        }}
      >
        <View role="row" className="tcal-row tcal-weekdays">
          {weekdays.slice(first, 7).map((d) => (
            <View key={d} role="columnheader" aria-label={d} className="tcal-weekday">
              <Text>{d}</Text>
            </View>
          ))}
          {weekdays.slice(0, first).map((d) => (
            <View key={d} role="columnheader" aria-label={d} className="tcal-weekday">
              <Text>{d}</Text>
            </View>
          ))}
        </View>
        {rows.map((row) => (
          <CalendarRow
            key={row}
            row={row}
            lead={lead}
            dim={dim}
            year={viewY}
            month={viewM}
            value={current}
            today={today}
            min={min}
            max={max}
            disabled={disabled}
            onSelect={(k: int) => {
              !disabled && setOwn(k);
              !disabled && k !== current && onChange(k);
              !disabled && onPick(k);
            }}
          />
        ))}
      </View>
    </View>
  );
}

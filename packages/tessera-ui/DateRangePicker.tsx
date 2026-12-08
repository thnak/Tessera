// SPDX-License-Identifier: MIT

// `DateRangePicker`, a date range field with a two-month calendar popup of the Instrument library
// (docs/specs/components/DateRangePicker.md). A field-looking `button` (named by `label`, showing
// `yyyy-mm-dd – yyyy-mm-dd` or `placeholder`) opens a `RangeCalendar` (RangeCalendar.tsx) in a
// declarative `<Overlay>` (ADR-081) anchored under it: focus moves into the popup, Escape or a press
// outside closes it and focus returns to the field. Two clicks pick the range (the second closes the
// popup, the order is swapped when reversed). Dates are `int` keys `yyyymmdd`, `0` = none; `min`,
// `max`, `minDays`, `maxDays`, `months` (1 or 2, default 2), `today`, `firstDay`, `weekdays`, `monthNames`
// pass through. Uncontrolled from `defaultStart`/`defaultEnd`, or `controlled` with `start`/`end`; the
// pair is reported as `onStartChange(lo)` then `onEndChange(hi)`, each only when it changed (scalar
// callbacks carry one int, so a record or two-argument callback is not available), and
// `onComplete()` once after a completed pick. The app maps the ints to a zone with
// `tessera::time::DateOnly` (see the spec). Parts: `tdr`, `tdr-field`, `tdr-value`, `tdr-glyph`,
// `tdr-pop`, from `daterangepicker.css`.

import { useRef, useState } from "tessera";
import { RangeCalendar } from "./RangeCalendar";

export type DateRangePickerProps = {
  label: string;
  placeholder?: string;
  separator?: string;
  start?: int;
  end?: int;
  defaultStart?: int;
  defaultEnd?: int;
  controlled?: boolean;
  today?: int;
  min?: int;
  max?: int;
  minDays?: int;
  maxDays?: int;
  months?: int;
  firstDay?: int;
  weekdays?: string[];
  monthNames?: string[];
  disabled?: boolean;
  onStartChange?: (value: int) => void;
  onEndChange?: (value: int) => void;
  onComplete?: () => void;
};

export function DateRangePicker({
  label,
  placeholder = "Select dates",
  separator = " – ",
  start = 0,
  end = 0,
  defaultStart = 0,
  defaultEnd = 0,
  controlled = false,
  today = 0,
  min = 0,
  max = 0,
  minDays = 1,
  maxDays = 0,
  months = 2,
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
  onStartChange,
  onEndChange,
  onComplete,
}: DateRangePickerProps) {
  const [open, setOpen] = useState<boolean>(false);
  const [ownS, setOwnS] = useState<int>(defaultStart);
  const [ownE, setOwnE] = useState<int>(defaultEnd);
  const trigger = useRef<View>(null);
  const curS = controlled ? start : ownS;
  const curE = controlled ? end : ownE;
  const sy = toInt(floor(curS / 10000));
  const sm = toInt(floor((curS - 10000 * sy) / 100));
  const sd = curS - 10000 * sy - 100 * sm;
  const ey = toInt(floor(curE / 10000));
  const em = toInt(floor((curE - 10000 * ey) / 100));
  const ed = curE - 10000 * ey - 100 * em;
  return (
    <View className="tdr">
      <View
        ref={trigger}
        role="button"
        tabIndex={0}
        aria-label={label}
        aria-expanded={open ? "true" : "false"}
        aria-disabled={disabled}
        className={`tdr-field ${disabled ? "tdr-disabled" : "tdr-enabled"} ${open ? "tdr-open" : "tdr-closed"} ${curS > 0 && curE > 0 ? "tdr-filled" : "tdr-empty"}`}
        onClick={() => !disabled && setOpen(!open)}
      >
        <Text className="tdr-value">
          {curS > 0 &&
            curE > 0 ? `${sy}-${sm < 10 ? "0" : ""}${sm}-${sd < 10 ? "0" : ""}${sd}${separator}${ey}-${em < 10 ? "0" : ""}${em}-${ed < 10 ? "0" : ""}${ed}` : placeholder}
        </Text>
        <Text aria-hidden={true} className="tdr-glyph">▾</Text>
      </View>
      <Overlay
        open={open}
        anchor={trigger}
        layer="overlay"
        side="bottom"
        align="start"
        gap={4}
        focus="content"
        id="date-range-picker"
        onDismiss={() => setOpen(false)}
      >
        <View role="dialog" aria-label={label} className="tdr-pop">
          <RangeCalendar
            label={label}
            controlled={true}
            start={curS}
            end={curE}
            today={today}
            min={min}
            max={max}
            minDays={minDays}
            maxDays={maxDays}
            months={months}
            firstDay={firstDay}
            weekdays={weekdays}
            monthNames={monthNames}
            onStartChange={(k: int) => {
              setOwnS(k);
              onStartChange(k);
            }}
            onEndChange={(k: int) => {
              setOwnE(k);
              onEndChange(k);
            }}
            onComplete={() => {
              onComplete();
              setOpen(false);
            }}
          />
        </View>
      </Overlay>
    </View>
  );
}

// SPDX-License-Identifier: MIT

// `DateTimePicker`, a date and time field with one popover of the Instrument library
// (docs/specs/components/DateTimePicker.md). A field-looking `button` (named by `label`, showing
// `yyyy-mm-dd hh:mm`, `--:--` for a missing half, or `placeholder`) opens a `dialog` in a declarative
// `<Overlay>` (ADR-081) under it: a presets row (built-in `Now` and `Clear` plus the app's own
// controls in the `children` slot, the component's one slot), then a `Calendar` (Calendar.tsx) beside a
// `TimePanel` (TimePanel.tsx), then a footer with the optional `zone` label and `Done`. Escape or a press
// outside closes it and focus returns to the field; picking does not close it (two inputs).
// The date is an `int` `yyyymmdd` (`0` = none), the time an `int` `hhmm` (999999 = none), exactly as
// `Calendar` and `TimePicker` take them; `today`/`now` (the app's clock, there is none in a component)
// mark the Calendar cell and feed the `Now` preset (hidden when `today` is 0 or `now` is 999999).
// `zone` is a display label only (for example `Europe/Paris`): the component never converts, the app
// maps the two ints with `tessera::time::LocalDateTime` and `ZoneDatabase` (see the spec). Uncontrolled
// from `defaultDate`/`defaultTime`, or `controlled` with `date`/`time`; `onDateChange(key)` and
// `onTimeChange(key)` fire when that half changes (scalar callbacks carry one int). `minDate`/`maxDate`
// bound the Calendar; the time has no range here (a date-dependent range needs a record).
// Parts: `tdt`, `tdt-field`, `tdt-value`, `tdt-zone`, `tdt-glyph`, `tdt-pop`, `tdt-presets`, `tdt-preset`,
// `tdt-body`, `tdt-foot`, `tdt-done`, from `datetimepicker.css`.

import { Children, useRef, useState } from "tessera";
import { Calendar } from "./Calendar";
import { TimePanel } from "./TimePanel";

export type DateTimePickerProps = {
  label: string;
  placeholder?: string;
  zone?: string;
  nowLabel?: string;
  clearLabel?: string;
  doneLabel?: string;
  date?: int;
  time?: int;
  defaultDate?: int;
  defaultTime?: int;
  controlled?: boolean;
  today?: int;
  now?: int;
  minDate?: int;
  maxDate?: int;
  firstDay?: int;
  weekdays?: string[];
  monthNames?: string[];
  twelveHour?: boolean;
  step?: int;
  amLabel?: string;
  pmLabel?: string;
  hourLabel?: string;
  minuteLabel?: string;
  disabled?: boolean;
  onDateChange?: (value: int) => void;
  onTimeChange?: (value: int) => void;
  children: Children;
};

export function DateTimePicker({
  label,
  placeholder = "Select date and time",
  zone = "",
  nowLabel = "Now",
  clearLabel = "Clear",
  doneLabel = "Done",
  date = 0,
  time = 999999,
  defaultDate = 0,
  defaultTime = 999999,
  controlled = false,
  today = 0,
  now = 999999,
  minDate = 0,
  maxDate = 0,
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
  twelveHour = false,
  step = 1,
  amLabel = "AM",
  pmLabel = "PM",
  hourLabel = "Hour",
  minuteLabel = "Minute",
  disabled = false,
  onDateChange,
  onTimeChange,
  children,
}: DateTimePickerProps) {
  const [open, setOpen] = useState<boolean>(false);
  const [ownD, setOwnD] = useState<int>(defaultDate);
  const [ownT, setOwnT] = useState<int>(defaultTime);
  const trigger = useRef<View>(null);
  const curD = controlled ? date : ownD;
  const curT = controlled ? time : ownT;
  const y = toInt(floor(curD / 10000));
  const mo = toInt(floor((curD - 10000 * y) / 100));
  const d = curD - 10000 * y - 100 * mo;
  const hasT = curT >= 0 && curT <= 2359;
  const th = toInt(floor((hasT ? curT : 0) / 100));
  const tm = (hasT ? curT : 0) - 100 * th;
  const ds = curD > 0 ? `${y}-${mo < 10 ? "0" : ""}${mo}-${d < 10 ? "0" : ""}${d}` : "----------";
  const ts = hasT ? `${th < 10 ? "0" : ""}${th}:${tm < 10 ? "0" : ""}${tm}` : "--:--";
  return (
    <View className="tdt">
      <View
        ref={trigger}
        role="button"
        tabIndex={0}
        aria-label={label}
        aria-expanded={open ? "true" : "false"}
        aria-disabled={disabled}
        className={`tdt-field ${disabled ? "tdt-disabled" : "tdt-enabled"} ${open ? "tdt-open" : "tdt-closed"} ${curD > 0 || hasT ? "tdt-filled" : "tdt-empty"}`}
        onClick={() => !disabled && setOpen(!open)}
      >
        <Text className="tdt-value">{curD > 0 || hasT ? `${ds} ${ts}` : placeholder}</Text>
        <Text className="tdt-zone">{zone}</Text>
        <Text aria-hidden={true} className="tdt-glyph">▾</Text>
      </View>
      <Overlay
        open={open}
        anchor={trigger}
        layer="overlay"
        side="bottom"
        align="start"
        gap={4}
        focus="content"
        id="date-time-picker"
        onDismiss={() => setOpen(false)}
      >
        <View role="dialog" aria-label={label} className="tdt-pop">
          <View role="group" aria-label={label} className="tdt-presets">
            {today > 0 && now <= 2359 && (
              <View
                role="button"
                tabIndex={0}
                aria-label={nowLabel}
                className="tdt-preset"
                onClick={() => {
                  setOwnD(today);
                  setOwnT(now);
                  today !== curD && onDateChange(today);
                  now !== curT && onTimeChange(now);
                }}
              >
                <Text>{nowLabel}</Text>
              </View>
            )}
            <View
              role="button"
              tabIndex={0}
              aria-label={clearLabel}
              className="tdt-preset"
              onClick={() => {
                setOwnD(0);
                setOwnT(999999);
                curD !== 0 && onDateChange(0);
                curT !== 999999 && onTimeChange(999999);
              }}
            >
              <Text>{clearLabel}</Text>
            </View>
            {children}
          </View>
          <View className="tdt-body">
            <Calendar
              label={label}
              controlled={true}
              value={curD}
              today={today}
              min={minDate}
              max={maxDate}
              firstDay={firstDay}
              weekdays={weekdays}
              monthNames={monthNames}
              onPick={(k: int) => {
                setOwnD(k);
                k !== curD && onDateChange(k);
              }}
            />
            <TimePanel
              label={label}
              value={curT}
              seconds={false}
              twelveHour={twelveHour}
              step={step}
              secondStep={1}
              min={0}
              max={0}
              amLabel={amLabel}
              pmLabel={pmLabel}
              hourLabel={hourLabel}
              minuteLabel={minuteLabel}
              secondLabel="Second"
              disabled={disabled}
              onChange={(k: int) => {
                setOwnT(k);
                k !== curT && onTimeChange(k);
              }}
            />
          </View>
          <View className="tdt-foot">
            <Text className="tdt-zone-note">{zone}</Text>
            <View
              role="button"
              tabIndex={0}
              aria-label={doneLabel}
              className="tdt-done"
              onClick={() => setOpen(false)}
            >
              <Text>{doneLabel}</Text>
            </View>
          </View>
        </View>
      </Overlay>
    </View>
  );
}

// SPDX-License-Identifier: MIT

// `TimePanel`, the hour/minute/second columns of the Instrument library's time inputs
// (docs/specs/components/TimePicker.md), shared by `TimePicker` (inline and popup) and
// `DateTimePicker`. Stateless: it shows `value` and reports every change through `onChange(key)`.
// A time is an `int` `hhmm` (`hhmmss` with `seconds`), 999999 = none (00:00 is a valid time, so 0 cannot
// mean none; any value above 235959 is no time). Columns: hours (24, or 12 plus an AM/PM column with `twelveHour`), minutes in
// `step`s, optional seconds in `secondStep`s; the column names, `amLabel` and `pmLabel` are props
// (no locale in the component). `min`/`max` (same encoding, 0 = unbounded) disable out-of-range
// options and clamp every pick. Parts: `ttm`, from `timepicker.css`, plus TimeColumn's.

import { TimeColumn } from "./TimeColumn";

export type TimePanelProps = {
  label: string;
  value: int;
  seconds: boolean;
  twelveHour: boolean;
  step: int;
  secondStep: int;
  min: int;
  max: int;
  amLabel: string;
  pmLabel: string;
  hourLabel: string;
  minuteLabel: string;
  secondLabel: string;
  disabled: boolean;
  onChange: (value: int) => void;
};

export function TimePanel({
  label,
  value,
  seconds,
  twelveHour,
  step,
  secondStep,
  min,
  max,
  amLabel,
  pmLabel,
  hourLabel,
  minuteLabel,
  secondLabel,
  disabled,
  onChange,
}: TimePanelProps) {
  const has = value >= 0 && value <= (seconds ? 235959 : 2359);
  const v = has ? value : 0;
  const h = seconds ? toInt(floor(v / 10000)) : toInt(floor(v / 100));
  const mi = seconds ? toInt(floor((v - 10000 * h) / 100)) : v - 100 * h;
  const s = seconds ? v - 10000 * h - 100 * mi : 0;
  return (
    <View role="group" aria-label={label} className="ttm">
      <TimeColumn
        label={hourLabel}
        kind={0}
        step={1}
        twelve={twelveHour}
        has={has}
        h={h}
        mi={mi}
        s={s}
        seconds={seconds}
        min={min}
        max={max}
        amLabel={amLabel}
        pmLabel={pmLabel}
        disabled={disabled}
        onSelect={onChange}
      />
      <TimeColumn
        label={minuteLabel}
        kind={1}
        step={step}
        twelve={twelveHour}
        has={has}
        h={h}
        mi={mi}
        s={s}
        seconds={seconds}
        min={min}
        max={max}
        amLabel={amLabel}
        pmLabel={pmLabel}
        disabled={disabled}
        onSelect={onChange}
      />
      {seconds && (
        <TimeColumn
          label={secondLabel}
          kind={2}
          step={secondStep}
          twelve={twelveHour}
          has={has}
          h={h}
          mi={mi}
          s={s}
          seconds={seconds}
          min={min}
          max={max}
          amLabel={amLabel}
          pmLabel={pmLabel}
          disabled={disabled}
          onSelect={onChange}
        />
      )}
      {twelveHour && (
        <TimeColumn
          label={amLabel}
          kind={3}
          step={1}
          twelve={twelveHour}
          has={has}
          h={h}
          mi={mi}
          s={s}
          seconds={seconds}
          min={min}
          max={max}
          amLabel={amLabel}
          pmLabel={pmLabel}
          disabled={disabled}
          onSelect={onChange}
        />
      )}
    </View>
  );
}

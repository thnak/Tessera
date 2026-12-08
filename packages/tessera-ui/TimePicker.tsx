// SPDX-License-Identifier: MIT

// `TimePicker`, a time field with a column popup, or the columns embedded, of the Instrument library
// (docs/specs/components/TimePicker.md). The popup variant is a field-looking `button` (named by
// `label`, showing `hh:mm`, `hh:mm:ss` or `h:mm AM`, else `placeholder`) that opens a `TimePanel`
// (TimePanel.tsx) in a declarative `<Overlay>` (ADR-081) under it: focus moves into the popup, Escape or a
// press outside closes it and focus returns to the field; the `Done` button closes it too. With
// `embedded` the columns render in place and there is no field or overlay. The value is an `int` `hhmm`
// (`hhmmss` with `seconds`), 999999 = none (any value above 235959); `min`/`max` use the same encoding (0 = unbounded);
// `twelveHour` adds an AM/PM column; `step` and `secondStep` are the minute and second steps (1 to 30).
// Uncontrolled from `defaultValue`, or `controlled` with `value`; `onChange(key)` fires on every change
// of the time (a pick, a typed digit), only when it changed. The app maps `hhmm` to a zone with
// `tessera::time::LocalDateTime` (see the spec). Parts: `ttp`, `ttp-field`, `ttp-value`, `ttp-glyph`,
// `ttp-pop`, `ttp-done`, from `timepicker.css`.

import { useRef, useState } from "tessera";
import { TimePanel } from "./TimePanel";

export type TimePickerProps = {
  label: string;
  placeholder?: string;
  doneLabel?: string;
  value?: int;
  defaultValue?: int;
  controlled?: boolean;
  embedded?: boolean;
  seconds?: boolean;
  twelveHour?: boolean;
  step?: int;
  secondStep?: int;
  min?: int;
  max?: int;
  amLabel?: string;
  pmLabel?: string;
  hourLabel?: string;
  minuteLabel?: string;
  secondLabel?: string;
  disabled?: boolean;
  onChange?: (value: int) => void;
};

export function TimePicker({
  label,
  placeholder = "Select a time",
  doneLabel = "Done",
  value = 999999,
  defaultValue = 999999,
  controlled = false,
  embedded = false,
  seconds = false,
  twelveHour = false,
  step = 1,
  secondStep = 1,
  min = 0,
  max = 0,
  amLabel = "AM",
  pmLabel = "PM",
  hourLabel = "Hour",
  minuteLabel = "Minute",
  secondLabel = "Second",
  disabled = false,
  onChange,
}: TimePickerProps) {
  const [open, setOpen] = useState<boolean>(false);
  const [own, setOwn] = useState<int>(defaultValue);
  const trigger = useRef<View>(null);
  const current = controlled ? value : own;
  const has = current >= 0 && current <= (seconds ? 235959 : 2359);
  const v = has ? current : 0;

  const h = seconds ? toInt(floor(v / 10000)) : toInt(floor(v / 100));
  const mi = seconds ? toInt(floor((v - 10000 * h) / 100)) : v - 100 * h;
  const s = seconds ? v - 10000 * h - 100 * mi : 0;
  const h12 = h - 12 * toInt(floor(h / 12));
  const shown = twelveHour ? (h12 === 0 ? 12 : h12) : h;
  return (
    <View className="ttp">
      {!embedded && (
        <View
          ref={trigger}
          role="button"
          tabIndex={0}
          aria-label={label}
          aria-expanded={open ? "true" : "false"}
          aria-disabled={disabled}
          className={`ttp-field ${disabled ? "ttp-disabled" : "ttp-enabled"} ${open ? "ttp-open" : "ttp-closed"} ${has ? "ttp-filled" : "ttp-empty"}`}
          onClick={() => !disabled && setOpen(!open)}
        >
          <Text className="ttp-value">
            {has ? `${!twelveHour && shown < 10 ? "0" : ""}${shown}:${mi < 10 ? "0" : ""}${mi}${seconds ? ":" : ""}${seconds && s < 10 ? "0" : ""}${seconds ? s : ""}${twelveHour ? " " : ""}${twelveHour ? (h >= 12 ? pmLabel : amLabel) : ""}` : placeholder}
          </Text>
          <Text aria-hidden={true} className="ttp-glyph">▾</Text>
        </View>
      )}
      {embedded && (
        <TimePanel
          label={label}
          value={current}
          seconds={seconds}
          twelveHour={twelveHour}
          step={step}
          secondStep={secondStep}
          min={min}
          max={max}
          amLabel={amLabel}
          pmLabel={pmLabel}
          hourLabel={hourLabel}
          minuteLabel={minuteLabel}
          secondLabel={secondLabel}
          disabled={disabled}
          onChange={(k: int) => {
            setOwn(k);
            k !== current && onChange(k);
          }}
        />
      )}
      <Overlay
        open={open && !embedded}
        anchor={trigger}
        layer="overlay"
        side="bottom"
        align="start"
        gap={4}
        focus="content"
        id="time-picker"
        onDismiss={() => setOpen(false)}
      >
        <View role="dialog" aria-label={label} className="ttp-pop">
          <TimePanel
            label={label}
            value={current}
            seconds={seconds}
            twelveHour={twelveHour}
            step={step}
            secondStep={secondStep}
            min={min}
            max={max}
            amLabel={amLabel}
            pmLabel={pmLabel}
            hourLabel={hourLabel}
            minuteLabel={minuteLabel}
            secondLabel={secondLabel}
            disabled={disabled}
            onChange={(k: int) => {
              setOwn(k);
              k !== current && onChange(k);
            }}
          />
          <View
            role="button"
            tabIndex={0}
            aria-label={doneLabel}
            className="ttp-done"
            onClick={() => setOpen(false)}
          >
            <Text>{doneLabel}</Text>
          </View>
        </View>
      </Overlay>
    </View>
  );
}

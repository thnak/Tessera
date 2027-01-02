// SPDX-License-Identifier: MIT

// `DatePicker`, a date field with a calendar popup of the Instrument library
// (docs/specs/components/DatePicker.md). The field is a bordered row: by default a `button` named by
// `label` showing the ISO date `yyyy-mm-dd` (`dd/mm/yyyy` with `dayFirst`) or `placeholder`; with `typeable` a `TextInput` named
// `label` that takes a typed `yyyymmdd` (shown the same way) plus a separate "open calendar" button. Either way a
// `Calendar` (Calendar.tsx) opens in a declarative `<Overlay>` (ADR-081) anchored under the row: focus
// moves into the popup, Escape or a press outside closes it and focus returns to the row, picking a
// day or a preset closes it. The date is the same `int` key `yyyymmdd` (`0` = none) as Calendar's;
// `min`, `max`, `today`, `firstDay`, `months`, `showWeekNumbers`, `markedDays`, `disabledDays`, `weekdays`,
// `monthNames` pass through. Uncontrolled from `defaultValue`, or `controlled` with `value`; `onChange(key)`
// fires when the date changes. `label` shows above the field, as TextField's does; `hideLabel` keeps
// it as the accessible name only.
//
// Typing: the text is parsed on Enter and on blur. The code generator cannot emit a string `slice` yet
// (only the list form), so a typed date is the eight digits `yyyymmdd`, read whole by the strict
// `parseIntOr`; its length must be 8, then the month and the day are checked against the month length
// (leap years included) and `min`/`max`/`disabledDays`. A bad text keeps the draft and
// shows `invalidMessage` or `rangeMessage` as an alert under the field; typing again clears the message;
// an empty text clears the date. `clearable` shows a Clear button while a date is set. `presetLabels`
// and `presetDays` (keys, computed by the app from its clock) show a `CalendarPresets` list at the
// inline-start side (`presetsPlacement="start"`), as a row below the calendar (`"bottom"`) or both
// (`"both"`). Parts: `tdp`, `tdp-label`, `tdp-row`, `tdp-trigger`, `tdp-field`, `tdp-input`, `tdp-value`, `tdp-glyph`, `tdp-clear`,
// `tdp-open-btn`, `tdp-error`, `tdp-pop`, `tdp-body`, `tdp-main`, from `datepicker.css`.

import { KeyEvent, TextChangeEvent, useRef, useState } from "tessera";
import { Calendar } from "./Calendar";
import { CalendarPresets } from "./CalendarPresets";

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
  months?: int;
  showWeekNumbers?: boolean;
  markedDays?: int[];
  disabledDays?: int[];
  weekdays?: string[];
  monthNames?: string[];
  typeable?: boolean;
  clearable?: boolean;
  clearLabel?: string;
  openLabel?: string;
  invalidMessage?: string;
  rangeMessage?: string;
  presetLabels?: string[];
  presetDays?: int[];
  presetsPlacement?: string;
  presetsLabel?: string;
  dayFirst?: boolean;
  disabled?: boolean;
  hideLabel?: boolean;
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
  months = 1,
  showWeekNumbers = false,
  markedDays = [],
  disabledDays = [],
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
  typeable = false,
  clearable = false,
  clearLabel = "Clear date",
  openLabel = "Open calendar",
  invalidMessage = "Enter a date as yyyymmdd",
  rangeMessage = "That date is not available",
  presetLabels = [],
  presetDays = [],
  presetsPlacement = "start",
  presetsLabel = "Presets",
  dayFirst = false,
  disabled = false,
  hideLabel = false,
  onChange,
}: DatePickerProps) {
  const [open, setOpen] = useState<boolean>(false);
  const [own, setOwn] = useState<int>(defaultValue);
  const [editing, setEditing] = useState<boolean>(false);
  const [draft, setDraft] = useState<string>("");
  const [shown, setShown] = useState<boolean>(false);
  const trigger = useRef<View>(null);
  const current = controlled ? value : own;
  const y = toInt(floor(current / 10000));
  const rest = current - 10000 * y;
  const m = toInt(floor(rest / 100));
  const d = rest - 100 * m;
  const iso = `${y}-${m < 10 ? "0" : ""}${m}-${d < 10 ? "0" : ""}${d}`;
  const dmy = `${d < 10 ? "0" : ""}${d}/${m < 10 ? "0" : ""}${m}/${y}`;
  const text = draft.trim();
  const tkey = parseIntOr(text, 0);
  const ty = toInt(floor(tkey / 10000));
  const tm = toInt(floor((tkey - 10000 * ty) / 100));
  const td = tkey - 10000 * ty - 100 * tm;
  const tleap = (ty - 4 * toInt(floor(ty / 4)) === 0 && ty - 100 * toInt(floor(ty / 100)) !== 0) ||
    ty - 400 * toInt(floor(ty / 400)) === 0;
  const tdim = tm === 2 ? (tleap ? 29 : 28) : tm === 4 ||
    tm === 6 ||
    tm === 9 ||
    tm === 11 ? 30 : 31;
  const shaped = length(text) === 8 && ty >= 1000 && tm >= 1 && tm <= 12 && td >= 1 && td <= tdim;
  const inRange = (min === 0 || tkey >= min) &&
    (max === 0 || tkey <= max) &&
    length(disabledDays.filter((k) => k === tkey)) === 0;
  const empty = text === "";
  const good = shaped && inRange;
  const tnew = empty ? 0 : tkey;
  const bad = editing && !empty && !good;
  const message = shown && bad ? (shaped ? rangeMessage : invalidMessage) : "";
  const count = length(presetLabels);
  const atStart = count > 0 && (presetsPlacement === "start" || presetsPlacement === "both");
  const atBottom = count > 0 && (presetsPlacement === "bottom" || presetsPlacement === "both");
  const showClear = clearable && !disabled && (current > 0 || (editing && !empty));
  return (
    <View className="tdp">
      {!hideLabel && <Text part="field-label" className="tdp-label">{label}</Text>}
      <View
        ref={trigger}
        onKeyDown={(e: KeyEvent) => {
          if (e.key === "Enter" && editing && (empty || good)) {
            if (tnew !== current) {
              onChange(tnew);
            }
            setOwn(tnew);
            setEditing(false);
          }
          if (e.key === "Enter" && bad) {
            setShown(true);
          }
          if (e.key === "ArrowDown" && !disabled) {
            e.preventDefault();
            setOpen(true);
          }
        }}
        className={`tdp-row ${disabled ? "tdp-disabled" : "tdp-enabled"} ${open ? "tdp-open" : "tdp-closed"} ${current > 0 ? "tdp-filled" : "tdp-empty"} ${message !== "" ? "tdp-invalid" : "tdp-valid"}`}
      >
        {!typeable && (
          <View
            role="button"
            tabIndex={0}
            aria-label={label}
            aria-expanded={open ? "true" : "false"}
            aria-haspopup="dialog"
            aria-disabled={disabled}
            className="tdp-trigger tdp-field"
            onClick={() => !disabled && setOpen(!open)}
          >
            <Text className="tdp-value">{current > 0 ? (dayFirst ? dmy : iso) : placeholder}</Text>
            <Text aria-hidden={true} className="tdp-glyph">v</Text>
          </View>
        )}
        {typeable && (
          <TextInput
            className="tdp-input"
            aria-label={label}
            aria-invalid={message !== ""}
            value={editing ? draft : current > 0 ? `${current}` : ""}
            placeholder={placeholder}
            disabled={disabled}
            aria-disabled={disabled}
            onChange={(e: TextChangeEvent) => {
              setEditing(true);
              setShown(false);
              setDraft(e.value);
            }}
            onBlur={() => {
              if (editing && (empty || good)) {
                if (tnew !== current) {
                  onChange(tnew);
                }
                setOwn(tnew);
                setEditing(false);
              }
              if (bad) {
                setShown(true);
              }
            }}
          />
        )}
        {showClear && (
          <View
            role="button"
            tabIndex={0}
            aria-label={clearLabel}
            className="tdp-clear"
            onClick={() => {
              current > 0 && onChange(0);
              setOwn(0);
              setEditing(false);
              setShown(false);
            }}
          >
            <Text aria-hidden={true}>×</Text>
          </View>
        )}
        {typeable && (
          <View
            role="button"
            tabIndex={0}
            aria-label={openLabel}
            aria-expanded={open ? "true" : "false"}
            aria-haspopup="dialog"
            aria-disabled={disabled}
            className="tdp-open-btn"
            onClick={() => !disabled && setOpen(!open)}
          >
            <Text aria-hidden={true} className="tdp-glyph">v</Text>
          </View>
        )}
      </View>
      {message !== "" && <View role="alert" className="tdp-error"><Text>{message}</Text></View>}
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
          <View className="tdp-body">
            {atStart && (
              <CalendarPresets
                label={presetsLabel}
                presetLabels={presetLabels}
                presetDays={presetDays}
                orientation="list"
                value={current}
                min={min}
                max={max}
                onSelect={(k: int) => {
                  k !== current && onChange(k);
                  setOwn(k);
                  setEditing(false);
                  setShown(false);
                  setOpen(false);
                }}
              />
            )}
            <View className="tdp-main">
              <Calendar
                label={label}
                controlled={true}
                value={current}
                today={today}
                min={min}
                max={max}
                firstDay={firstDay}
                months={months}
                showWeekNumbers={showWeekNumbers}
                markedDays={markedDays}
                disabledDays={disabledDays}
                weekdays={weekdays}
                monthNames={monthNames}
                onPick={(k: int) => {
                  k !== current && onChange(k);
                  setOwn(k);
                  setEditing(false);
                  setShown(false);
                  setOpen(false);
                }}
              />
              {atBottom && (
                <CalendarPresets
                  label={presetsLabel}
                  presetLabels={presetLabels}
                  presetDays={presetDays}
                  orientation="row"
                  value={current}
                  min={min}
                  max={max}
                  onSelect={(k: int) => {
                    k !== current && onChange(k);
                    setOwn(k);
                    setEditing(false);
                    setShown(false);
                    setOpen(false);
                  }}
                />
              )}
            </View>
          </View>
        </View>
      </Overlay>
    </View>
  );
}

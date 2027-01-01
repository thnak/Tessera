// SPDX-License-Identifier: MIT

// `Calendar`, the date grid of the Instrument library (ADR-064, docs/specs/components/Calendar.md).
// A date is an `int` key `yyyymmdd` (20261208), `0` meaning none: the subset has no date type and no
// string slicing into dates, an `int` compares and orders like the date, and the C++ side converts it
// with `tessera::time::DateOnly::make(key / 10000, key / 100 % 100, key % 100)` (the arithmetic
// has no `%`: the code generator has no remainder yet, so it is floor and multiply, proved against
// `DateOnly` by `calendar_math` and `date_core_math`). `today` is passed in by the app (there is no
// clock in a component) and only marks the cell.
//
// The shown month is one int, `idx = year * 12 + month - 1`, so every move is one clamped addition.
// It starts at `viewDate`, else the value, else `today`, else 1970-01. Three views: the day grid
// (`months` 1 or 2 panes side by side, `CalendarMonth`), the month grid (`MonthGrid`) and the year
// grid (`YearGrid`). Pressing the title cycles day, month, year, day; picking a year opens that year's
// month grid and picking a month opens that month's day grid. The header buttons move a month, a year
// (month view) or twelve years (year view) and stop at the `min`/`max` bound (`0` = unbounded).
//
// State: uncontrolled from `defaultValue`, or `controlled` with `value`; the pick goes out through
// `onChange(key)` only when it changes; `onPick(key)` fires on every pick, even of the current day (a
// popup closes on it). `disabled` blocks picking and keeps the navigation. Extras: `showWeekNumbers`
// (ISO week column), `markedDays` (a dot and `markedLabel` in the day's name), `disabledDays`
// (individually blocked days). The range contract for a range picker that wraps this component
// (`rangeStart`, `rangeEnd`, `hoverDay`, `onDayHover`, the `tcal-in-range`/`tcal-range-start`/
// `tcal-range-end` classes) is the first section of Calendar.md. Keyboard: each grid is a
// `focusGroup="both"` (one Tab stop, arrows rove, Home/End jump), Enter and Space pick, and PageUp/PageDown
// move a month (a year in the month view, twelve years in the year view) from the focused day or
// month or year cell, which handles it and calls `onPage`. Shift+PageUp/PageDown for a year in the day view is not written: a generated handler
// cannot read the key modifiers yet (Calendar.md section 9), so the title cycles to the year views.
// Parts: `tcal`, `tcal-head`, `tcal-nav`,
// `tcal-title`, `tcal-panes`, plus CalendarMonth's, MonthGrid's, YearGrid's, CalendarRow's and
// CalendarDay's.

import { useEffect, useState } from "tessera";
import { CalendarMonth } from "./CalendarMonth";
import { MonthGrid } from "./MonthGrid";
import { YearGrid } from "./YearGrid";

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
  months?: int;
  showWeekNumbers?: boolean;
  markedDays?: int[];
  disabledDays?: int[];
  rangeStart?: int;
  rangeEnd?: int;
  hoverDay?: int;
  weekdays?: string[];
  monthNames?: string[];
  weekLabel?: string;
  markedLabel?: string;
  prevLabel?: string;
  nextLabel?: string;
  prevYearLabel?: string;
  nextYearLabel?: string;
  prevYearsLabel?: string;
  nextYearsLabel?: string;
  chooseMonthLabel?: string;
  chooseYearLabel?: string;
  chooseDayLabel?: string;
  disabled?: boolean;
  onChange?: (value: int) => void;
  onPick?: (value: int) => void;
  onDayHover?: (value: int) => void;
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
  months = 1,
  showWeekNumbers = false,
  markedDays = [],
  disabledDays = [],
  rangeStart = 0,
  rangeEnd = 0,
  hoverDay = 0,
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
  weekLabel = "Wk",
  markedLabel = "marked",
  prevLabel = "Previous month",
  nextLabel = "Next month",
  prevYearLabel = "Previous year",
  nextYearLabel = "Next year",
  prevYearsLabel = "Previous years",
  nextYearsLabel = "Next years",
  chooseMonthLabel = "Choose month",
  chooseYearLabel = "Choose year",
  chooseDayLabel = "Back to days",
  disabled = false,
  onChange,
  onPick,
  onDayHover,
}: CalendarProps) {
  const seed = viewDate > 0 ? viewDate : value > 0 ? value : defaultValue > 0 ? defaultValue : today > 0 ? today : 19700101;
  const sy = toInt(floor(seed / 10000));
  const sm = toInt(floor((seed - 10000 * sy) / 100));
  const [idx, setIdx] = useState<int>(sy * 12 + sm - 1);
  const [view, setView] = useState<int>(0);
  const [own, setOwn] = useState<int>(defaultValue);
  const current = controlled ? value : own;
  // `idx` is seeded once. A calendar built before its date is known (a closed popup, data that
  // arrives late) or whose date is changed from outside moves to that month.
  const anchor = current > 0 ? current : today;
  const anchorY = toInt(floor(anchor / 10000));
  const anchorIdx = anchorY * 12 + toInt(floor((anchor - 10000 * anchorY) / 100)) - 1;
  const [followed, setFollowed] = useState<int>(anchor);
  useEffect(() => {
    if (anchor !== followed) {
      setFollowed(anchor);
      if (viewDate === 0 && anchor > 0 && (anchorIdx < idx || anchorIdx >= idx + months)) {
        setIdx(anchorIdx);
      }
    }
  }, [controlled, value, own, today, viewDate, months, idx, followed]);
  const viewY = toInt(floor(idx / 12));
  const viewM = idx - 12 * viewY + 1;
  const nextIdx = idx + 1;
  const nextY = toInt(floor(nextIdx / 12));
  const nextM = nextIdx - 12 * nextY + 1;
  const pageOff = viewY - 12 * toInt(floor(viewY / 12));
  const ys = viewY - pageOff;
  const minY = toInt(floor(min / 10000));
  const maxY = toInt(floor(max / 10000));
  const minIdx = min > 0 ? minY * 12 + toInt(floor((min - 10000 * minY) / 100)) - 1 : -100000000;
  const maxIdx = max > 0 ? maxY * 12 + toInt(floor((max - 10000 * maxY) / 100)) - 1 : 100000000;
  const span = months > 1 && view === 0 ? 1 : 0;
  const hi = maxIdx - span;
  const unit = view === 0 ? 1 : view === 1 ? 12 : 144;
  const prevOff = min > 0 && (view === 0 ? idx <= minIdx : view === 1 ? viewY <= minY : ys <= minY);
  const nextOff = max > 0 &&
    (view === 0 ? idx >= hi : view === 1 ? viewY >= maxY : ys + 11 >= maxY);
  const dayView = view === 0;
  return (
    <View role="group" aria-label={label} className="tcal">
      <View className="tcal-head">
        <View
          role="button"
          tabIndex={0}
          aria-label={view === 0 ? prevLabel : view === 1 ? prevYearLabel : prevYearsLabel}
          aria-disabled={prevOff}
          className={`tcal-nav ${prevOff ? "tcal-nav-disabled" : "tcal-nav-enabled"}`}
          onClick={() => !prevOff && setIdx(clamp(idx - unit, minIdx, hi))}
        >
          <Text aria-hidden={true} className="tcal-glyph">‹</Text>
        </View>
        <View
          role="button"
          tabIndex={0}
          aria-live="polite"
          className="tcal-title"
          onClick={() => setView(view === 2 ? 0 : view + 1)}
        >
          {monthNames.slice(viewM - 1, viewM).map((name) => (
            <Text key={name} className="tcal-month" style={{ display: dayView ? "flex" : "none" }}>
              {name}
            </Text>
          ))}
          <Text
            className={`tcal-year ${dayView ? "tcal-year-after" : "tcal-year-alone"}`}
            style={{ display: view === 2 ? "none" : "flex" }}
          >
            {viewY}
          </Text>
          <Text
            className="tcal-year tcal-year-alone"
            style={{ display: view === 2 ? "flex" : "none" }}
          >
            {`${ys}-${ys + 11}`}
          </Text>
          <Text className="tcal-hint">
            {view === 0 ? chooseMonthLabel : view === 1 ? chooseYearLabel : chooseDayLabel}
          </Text>
        </View>
        <View
          role="button"
          tabIndex={0}
          aria-live="polite"
          className="tcal-title tcal-title-next"
          style={{ display: months > 1 && dayView ? "flex" : "none" }}
          onClick={() => setView(1)}
        >
          {monthNames.slice(nextM - 1, nextM).map((name) => (
            <Text key={name} className="tcal-month">{name}</Text>
          ))}
          <Text className="tcal-year tcal-year-after">{nextY}</Text>
          <Text className="tcal-hint">{chooseMonthLabel}</Text>
        </View>
        <View
          role="button"
          tabIndex={0}
          aria-label={view === 0 ? nextLabel : view === 1 ? nextYearLabel : nextYearsLabel}
          aria-disabled={nextOff}
          className={`tcal-nav ${nextOff ? "tcal-nav-disabled" : "tcal-nav-enabled"}`}
          onClick={() => !nextOff && setIdx(clamp(idx + unit, minIdx, hi))}
        >
          <Text aria-hidden={true} className="tcal-glyph">›</Text>
        </View>
      </View>
      {dayView && (
        <View className="tcal-panes">
          <CalendarMonth
            label={label}
            year={viewY}
            month={viewM}
            firstDay={firstDay}
            weekdays={weekdays}
            weekLabel={weekLabel}
            showWeekNumbers={showWeekNumbers}
            value={current}
            today={today}
            min={min}
            max={max}
            disabled={disabled}
            rangeStart={rangeStart}
            rangeEnd={rangeEnd}
            hoverDay={hoverDay}
            markedDays={markedDays}
            disabledDays={disabledDays}
            markedLabel={markedLabel}
            second={false}
            onSelect={(k: int) => {
              !disabled && k !== current && onChange(k);
              !disabled && setOwn(k);
              !disabled && onPick(k);
            }}
            onHover={(k: int) => onDayHover(k)}
            onPage={(step: int) => setIdx(clamp(idx + step * unit, minIdx, hi))}
          />
          {months > 1 && (
            <CalendarMonth
              label={label}
              year={nextY}
              month={nextM}
              firstDay={firstDay}
              weekdays={weekdays}
              weekLabel={weekLabel}
              showWeekNumbers={showWeekNumbers}
              value={current}
              today={today}
              min={min}
              max={max}
              disabled={disabled}
              rangeStart={rangeStart}
              rangeEnd={rangeEnd}
              hoverDay={hoverDay}
              markedDays={markedDays}
              disabledDays={disabledDays}
              markedLabel={markedLabel}
              second={true}
              onSelect={(k: int) => {
                !disabled && k !== current && onChange(k);
                !disabled && setOwn(k);
                !disabled && onPick(k);
              }}
              onHover={(k: int) => onDayHover(k)}
              onPage={(step: int) => setIdx(clamp(idx + step * unit, minIdx, hi))}
            />
          )}
        </View>
      )}
      {view === 1 && (
        <MonthGrid
          label={label}
          year={viewY}
          value={current}
          today={today}
          min={min}
          max={max}
          monthNames={monthNames}
          onPage={(step: int) => setIdx(clamp(idx + step * unit, minIdx, hi))}
          onSelect={(m: int) => {
            setIdx(viewY * 12 + m - 1);
            setView(0);
          }}
        />
      )}
      {view === 2 && (
        <YearGrid
          label={label}
          first={ys}
          offsets={[0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11]}
          value={current}
          today={today}
          min={min}
          max={max}
          onPage={(step: int) => setIdx(clamp(idx + step * unit, minIdx, hi))}
          onSelect={(y: int) => {
            setIdx(clamp(y * 12 + viewM - 1, minIdx, hi));
            setView(1);
          }}
        />
      )}
    </View>
  );
}

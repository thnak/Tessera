// SPDX-License-Identifier: MIT

// `CalendarRow`, one week row of a `Calendar` month grid (CalendarMonth.tsx,
// docs/specs/components/Calendar.md): seven `CalendarDay`s (CalendarDay.tsx). It exists because the
// code generator allows one list level per template (#1191), so the weeks are the outer list in
// `CalendarMonth` and the days the inner list here. `row` is the week index 0 to 5 and `lead` the
// blank cells before the 1st, so the row's first cell is day `row * 7 - lead + 1`; a row with no day of
// the month is hidden (`display: none`).
//
// With `showWeekNumbers` the row starts with a `rowheader` cell holding the ISO 8601 week number of the
// row's Thursday (the column whose weekday is Thursday for the shown `firstDay`): the ISO week of a
// date is `floor((dayOfYear + 6) / 7)` taken at its Thursday, whose ISO year is its own calendar
// year, so only the Thursday's day of the year is needed, rolled into the neighbouring year when the
// Thursday falls outside the shown month's year (proved against DateOnly by date_core_math).
// Parts: `tcal-row`, `tcal-weeknum`.

import { CalendarDay } from "./CalendarDay";
import { useState } from "tessera";

export type CalendarRowProps = {
  row: int;
  lead: int;
  dim: int;
  year: int;
  month: int;
  firstDay: int;
  value: int;
  today: int;
  min: int;
  max: int;
  disabled: boolean;
  showWeekNumbers: boolean;
  weekLabel: string;
  rangeStart: int;
  rangeEnd: int;
  hoverDay: int;
  markedDays: int[];
  disabledDays: int[];
  markedLabel: string;
  onSelect: (value: int) => void;
  onHover: (value: int) => void;
  onPage: (step: int) => void;
};

export function CalendarRow({
  row,
  lead,
  dim,
  year,
  month,
  firstDay,
  value,
  today,
  min,
  max,
  disabled,
  showWeekNumbers,
  weekLabel,
  rangeStart,
  rangeEnd,
  hoverDay,
  markedDays,
  disabledDays,
  markedLabel,
  onSelect,
  onHover,
  onPage,
}: CalendarRowProps) {
  const [cols, setCols] = useState<int[]>([0, 1, 2, 3, 4, 5, 6]);
  const thuCol = 11 - firstDay - 7 * toInt(floor((11 - firstDay) / 7));
  const thuOff = row * 7 + thuCol - lead + 1;
  const leap = (
    year - 4 * toInt(floor(year / 4)) === 0 && year - 100 * toInt(floor(year / 100)) !== 0
  ) ||
    year - 400 * toInt(floor(year / 400)) === 0;
  const py = year - 1;
  const prevLeap = (
    py - 4 * toInt(floor(py / 4)) === 0 && py - 100 * toInt(floor(py / 100)) !== 0
  ) ||
    py - 400 * toInt(floor(py / 400)) === 0;
  const raw = toInt(floor((367 * month - 362) / 12)) + (month > 2 ? (leap ? -1 : -2) : 0) + thuOff;
  const yearDays = leap ? 366 : 365;
  const doy = raw < 1 ? raw + (prevLeap ? 366 : 365) : raw > yearDays ? raw - yearDays : raw;
  const week = toInt(floor((doy + 6) / 7));
  return (
    <View
      role="row"
      className="tcal-row"
      style={{ display: row * 7 - lead + 1 <= dim ? "flex" : "none" }}
    >
      {showWeekNumbers && (
        <View role="rowheader" aria-label={`${weekLabel} ${week}`} className="tcal-weeknum">
          <Text>{week}</Text>
        </View>
      )}
      {cols.map((col) => (
        <CalendarDay
          key={col}
          year={year}
          month={month}
          off={row * 7 + col - lead + 1}
          dim={dim}
          value={value}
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
          onSelect={onSelect}
          onHover={onHover}
          onPage={onPage}
        />
      ))}
    </View>
  );
}

// SPDX-License-Identifier: MIT

// `CalendarMonth`, one month pane of a `Calendar` (Calendar.tsx, docs/specs/components/Calendar.md):
// the weekday header (with the week-number column head when `showWeekNumbers`) and six
// `CalendarRow`s inside a `grid`. It owns the month math so `Calendar` can show one or two panes
// from the same code: days in the month (`dim`), the weekday of the 1st by Zeller's congruence and the
// leading blanks (`lead`) for `firstDay`, all as floor-and-multiply integers because the code generator
// has no `%` yet (proved against DateOnly by calendar_math and date_core_math). The grid is a
// `focusGroup="both"` (one Tab stop, arrows rove and wrap inside the month, Home/End jump to the ends);
// it is named by the `label` and the ISO month so two panes have distinct names. The pointer leaving
// the grid calls `onHover(0)` (clears a range preview). Parts: `tcal-pane`, `tcal-grid`,
// `tcal-weekdays`, `tcal-weekday`.

import { CalendarRow } from "./CalendarRow";
import { useState } from "tessera";

export type CalendarMonthProps = {
  label: string;
  year: int;
  month: int;
  firstDay: int;
  weekdays: string[];
  weekLabel: string;
  showWeekNumbers: boolean;
  value: int;
  today: int;
  min: int;
  max: int;
  disabled: boolean;
  rangeStart: int;
  rangeEnd: int;
  hoverDay: int;
  markedDays: int[];
  disabledDays: int[];
  markedLabel: string;
  second: boolean;
  onSelect: (value: int) => void;
  onHover: (value: int) => void;
  onPage: (step: int) => void;
};

export function CalendarMonth({
  label,
  year,
  month,
  firstDay,
  weekdays,
  weekLabel,
  showWeekNumbers,
  value,
  today,
  min,
  max,
  disabled,
  rangeStart,
  rangeEnd,
  hoverDay,
  markedDays,
  disabledDays,
  markedLabel,
  second,
  onSelect,
  onHover,
  onPage,
}: CalendarMonthProps) {
  const [rows, setRows] = useState<int[]>([0, 1, 2, 3, 4, 5]);
  const first = clamp(firstDay, 0, 6);
  const y4 = year - 4 * toInt(floor(year / 4));
  const y100 = year - 100 * toInt(floor(year / 100));
  const y400 = year - 400 * toInt(floor(year / 400));
  const leap = (y4 === 0 && y100 !== 0) || y400 === 0;
  const dim = month === 2 ? (leap ? 29 : 28) : month === 4 ||
    month === 6 ||
    month === 9 ||
    month === 11 ? 30 : 31;
  const zm = month < 3 ? month + 12 : month;
  const zy = month < 3 ? year - 1 : year;
  const zj = toInt(floor(zy / 100));
  const zk = zy - 100 * zj;
  const zs = 1 + toInt(floor(13 * (zm + 1) / 5)) + zk + toInt(floor(zk / 4)) + toInt(
    floor(zj / 4)
  ) + 5 * zj;
  const zh = zs - 7 * toInt(floor(zs / 7));
  const dow = zh + 6 - 7 * toInt(floor((zh + 6) / 7));
  const lead = dow - first + 7 - 7 * toInt(floor((dow - first + 7) / 7));
  return (
    <View className={`tcal-pane ${second ? "tcal-pane-next" : "tcal-pane-first"}`}>
      <View
        role="grid"
        aria-label={second ? `${label} ${year}-${month < 10 ? "0" : ""}${month}` : label}
        focusGroup="both"
        windowing="off"
        className="tcal-grid"
        onPointerLeave={() => onHover(0)}
      >
        <View role="row" className="tcal-row tcal-weekdays">
          {showWeekNumbers && (
            <View
              role="columnheader"
              aria-label={weekLabel}
              className="tcal-weeknum tcal-weeknum-head"
            >
              <Text>{weekLabel}</Text>
            </View>
          )}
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
            year={year}
            month={month}
            firstDay={first}
            value={value}
            today={today}
            min={min}
            max={max}
            disabled={disabled}
            showWeekNumbers={showWeekNumbers}
            weekLabel={weekLabel}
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
    </View>
  );
}

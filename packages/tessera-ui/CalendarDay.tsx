// SPDX-License-Identifier: MIT

// `CalendarDay`, one cell of a `Calendar` month grid (Calendar.tsx, docs/specs/components/Calendar.md).
// The caller (CalendarRow) passes the cell as `off`, its day number counted from the 1st of the shown
// month (0 or less before the 1st, more than `dim` after the last day), so the cell derives its own
// date key `year * 10000 + month * 100 + off` (an `int` such as 20261208, see Calendar.md) and whether it
// is in the month, selected, today, marked, in the range, or out of the `min`/`max`/`disabledDays`
// bounds. A cell outside the month is an empty, hidden gridcell that only keeps the columns aligned.
// An in-month cell holds a focusable `button` named by the ISO date (locale-neutral) plus
// `markedLabel` when the day is marked; a disabled day is `aria-disabled` (the runtime skips it) and
// never calls `onSelect`. A pointer entering or focus landing on an enabled day calls `onHover(key)`
// (the range picker's preview). The range classes sit on the gridcell, so a band runs across the full
// cell width: `tcal-in-range` (the range ends included), `tcal-range-start`, `tcal-range-end`; with no
// `rangeEnd` yet, the band previews to `hoverDay`. Parts: `tcal-cell`, `tcal-day`,
// `tcal-day-<state>`, `tcal-dot`.

import { KeyEvent } from "tessera";

export type CalendarDayProps = {
  year: int;
  month: int;
  off: int;
  dim: int;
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
  onSelect: (value: int) => void;
  onHover: (value: int) => void;
  onPage: (step: int) => void;
};

export function CalendarDay({
  year,
  month,
  off,
  dim,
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
  onSelect,
  onHover,
  onPage,
}: CalendarDayProps) {
  const inMonth = off >= 1 && off <= dim;
  const key = year * 10000 + month * 100 + off;
  const blocked = length(disabledDays.filter((k) => k === key)) > 0;
  const out = disabled || blocked || (min > 0 && key < min) || (max > 0 && key > max);
  const selected = inMonth && key === value;
  const isToday = inMonth && key === today;
  const marked = inMonth && length(markedDays.filter((k) => k === key)) > 0;
  const rEnd = rangeEnd > 0 ? rangeEnd : hoverDay;
  const rLo = rangeStart < rEnd ? rangeStart : rEnd;
  const rHi = rangeStart < rEnd ? rEnd : rangeStart;
  const inRange = inMonth && rangeStart > 0 && rEnd > 0 && key >= rLo && key <= rHi;
  return (
    <View
      role="gridcell"
      aria-selected={selected || (inRange && rangeEnd > 0)}
      aria-hidden={!inMonth}
      className={`tcal-cell ${inMonth ? "tcal-cell-in" : "tcal-cell-out"} ${inRange ? "tcal-in-range" : ""} ${inRange && key === rLo ? "tcal-range-start" : ""} ${inRange && key === rHi ? "tcal-range-end" : ""}`}
    >
      {inMonth && (
        <View
          role="button"
          tabIndex={0}
          aria-label={`${year}-${month < 10 ? "0" : ""}${month}-${off < 10 ? "0" : ""}${off}${marked ? ", " + markedLabel : ""}`}
          aria-disabled={out}
          aria-current={isToday ? "date" : "false"}
          className={`tcal-day ${selected ? "tcal-day-selected" : "tcal-day-plain"} ${isToday ? "tcal-day-today" : "tcal-day-other"} ${out ? "tcal-day-disabled" : "tcal-day-enabled"} ${inRange && (key === rLo || key === rHi) ? "tcal-day-end" : ""}`}
          onClick={() => !out && onSelect(key)}
          onPointerEnter={() => !out && onHover(key)}
          onFocus={() => !out && onHover(key)}
          onKeyDown={(e: KeyEvent) => {
            (e.key === "PageUp" || e.key === "PageDown") && e.preventDefault();
            e.key === "PageUp" && onPage(-1);
            e.key === "PageDown" && onPage(1);
          }}
        >
          <Text>{off}</Text>
          {marked && <View aria-hidden={true} className="tcal-dot" />}
        </View>
      )}
    </View>
  );
}

// SPDX-License-Identifier: MIT

// `CalendarDay`, one cell of a `Calendar` month grid (Calendar.tsx, docs/specs/components/Calendar.md).
// The caller (Calendar) passes the cell as `off`, its day number counted from the 1st of the shown
// month (0 or less before the 1st, more than `dim` after the last day), so the cell derives its own
// date key `year * 10000 + month * 100 + off` (an `int` such as 20261208, see Calendar.md) and whether it
// is in the month, selected, today, or out of the `min`/`max` range. A cell outside the month is an
// empty, hidden gridcell that only keeps the columns aligned. An in-month cell holds a focusable
// `button` named by the ISO date (locale-neutral); a disabled day is `aria-disabled` (the runtime
// skips it) and never calls `onSelect`. Parts: `tcal-cell`, `tcal-day`, `tcal-day-<state>`.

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
  onSelect: (value: int) => void;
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
  onSelect,
  onPage,
}: CalendarDayProps) {
  const inMonth = off >= 1 && off <= dim;
  const key = year * 10000 + month * 100 + off;
  const out = disabled || (min > 0 && key < min) || (max > 0 && key > max);
  const selected = inMonth && key === value;
  const isToday = inMonth && key === today;
  return (
    <View
      role="gridcell"
      aria-selected={selected}
      aria-hidden={!inMonth}
      className={`tcal-cell ${inMonth ? "tcal-cell-in" : "tcal-cell-out"}`}
    >
      {inMonth && (
        <View
          role="button"
          tabIndex={0}
          aria-label={`${year}-${month < 10 ? "0" : ""}${month}-${off < 10 ? "0" : ""}${off}`}
          aria-disabled={out}
          aria-current={isToday ? "date" : "false"}
          className={`tcal-day ${selected ? "tcal-day-selected" : "tcal-day-plain"} ${isToday ? "tcal-day-today" : "tcal-day-other"} ${out ? "tcal-day-disabled" : "tcal-day-enabled"}`}
          onClick={() => !out && onSelect(key)}
          onKeyDown={(e: KeyEvent) => {
            e.key === "PageUp" && onPage(-1);
            e.key === "PageDown" && onPage(1);
          }}
        >
          <Text>{off}</Text>
        </View>
      )}
    </View>
  );
}

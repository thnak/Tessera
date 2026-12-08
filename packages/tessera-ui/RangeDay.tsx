// SPDX-License-Identifier: MIT

// `RangeDay`, one cell of a `RangeMonth` grid (RangeMonth.tsx, docs/specs/components/RangeCalendar.md).
// Like CalendarDay (a date is the int key `yyyymmdd`, the cell derives it from `year`, `month` and
// `off`, its day number from the 1st), plus the range look: `rs`/`re` are the shown range ends (0 =
// none; while the first click is waiting for the second they are the anchor and the hovered day, in
// order), the cell is `start`, `end` or `in` the range. `base` is the day count of the day before the
// 1st (the same civil day number as RangeCalendar's `anchorN`), so `base + off` against `anchorN` gives
// the span in days for the `minDays`/`maxDays` rule: while an anchor is waiting, a day that would make
// the span too short or too long is disabled like a day outside `min`/`max`. A disabled day is
// `aria-disabled` and never calls `onSelect`. Hover and focus report the day through `onHover` so the
// preview follows the pointer and the keyboard. Parts: `trc-cell`, `trc-day`, `trc-day-<state>`.

export type RangeDayProps = {
  year: int;
  month: int;
  off: int;
  dim: int;
  base: int;
  anchorN: int;
  rs: int;
  re: int;
  today: int;
  min: int;
  max: int;
  minDays: int;
  maxDays: int;
  disabled: boolean;
  startLabel: string;
  endLabel: string;
  onSelect: (value: int) => void;
  onHover: (value: int) => void;
};

export function RangeDay({
  year,
  month,
  off,
  dim,
  base,
  anchorN,
  rs,
  re,
  today,
  min,
  max,
  minDays,
  maxDays,
  disabled,
  startLabel,
  endLabel,
  onSelect,
  onHover,
}: RangeDayProps) {
  const inMonth = off >= 1 && off <= dim;
  const key = year * 10000 + month * 100 + off;
  const n = base + off;
  const span = (n > anchorN ? n - anchorN : anchorN - n) + 1;
  const badSpan = anchorN > 0 && (span < minDays || (maxDays > 0 && span > maxDays));
  const out = disabled || (min > 0 && key < min) || (max > 0 && key > max) || badSpan;
  const isStart = inMonth && rs > 0 && key === rs;
  const isEnd = inMonth && re > 0 && key === re;
  const within = inMonth && rs > 0 && re > 0 && key > rs && key < re;
  const isToday = inMonth && key === today;
  return (
    <View
      role="gridcell"
      aria-selected={isStart || isEnd || within}
      aria-hidden={!inMonth}
      className={`trc-cell ${inMonth ? "trc-cell-in" : "trc-cell-out"} ${within ? "trc-cell-between" : "trc-cell-apart"} ${isStart && re > rs ? "trc-cell-head" : "trc-cell-plain"} ${isEnd && re > rs ? "trc-cell-tail" : "trc-cell-plain"}`}
    >
      {inMonth && (
        <View
          role="button"
          tabIndex={0}
          aria-label={`${year}-${month < 10 ? "0" : ""}${month}-${off < 10 ? "0" : ""}${off}${isStart ? ", " : ""}${isStart ? startLabel : ""}${isEnd ? ", " : ""}${isEnd ? endLabel : ""}`}
          aria-disabled={out}
          aria-current={isToday ? "date" : "false"}
          className={`trc-day ${isStart || isEnd ? "trc-day-edge" : within ? "trc-day-in" : "trc-day-plain"} ${isToday ? "trc-day-today" : "trc-day-other"} ${out ? "trc-day-disabled" : "trc-day-enabled"}`}
          onClick={() => !out && onSelect(key)}
          onPointerEnter={() => !out && onHover(key)}
          onFocus={() => !out && onHover(key)}
        >
          <Text>{off}</Text>
        </View>
      )}
    </View>
  );
}

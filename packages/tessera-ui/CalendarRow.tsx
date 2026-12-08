// SPDX-License-Identifier: MIT

// `CalendarRow`, one week row of a `Calendar` month grid (Calendar.tsx, docs/specs/components/Calendar.md):
// seven `CalendarDay`s (CalendarDay.tsx). It exists because the code generator allows one list level
// per template (#1191), so the weeks are the outer list in `Calendar` and the days the inner list
// here. `row` is the week index 0 to 5 and `lead` the blank cells before the 1st, so the row's first
// cell is day `row * 7 - lead + 1`; a row with no day of the month is hidden (`display: none`).
// Parts: `tcal-row`.

import { CalendarDay } from "./CalendarDay";
import { useState } from "tessera";

export type CalendarRowProps = {
  row: int;
  lead: int;
  dim: int;
  year: int;
  month: int;
  value: int;
  today: int;
  min: int;
  max: int;
  disabled: boolean;
  onSelect: (value: int) => void;
  onPage: (step: int) => void;
};

export function CalendarRow({
  row,
  lead,
  dim,
  year,
  month,
  value,
  today,
  min,
  max,
  disabled,
  onSelect,
  onPage,
}: CalendarRowProps) {
  const [cols, setCols] = useState<int[]>([0, 1, 2, 3, 4, 5, 6]);
  return (
    <View
      role="row"
      className="tcal-row"
      style={{ display: row * 7 - lead + 1 <= dim ? "flex" : "none" }}
    >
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
          onSelect={onSelect}
          onPage={onPage}
        />
      ))}
    </View>
  );
}

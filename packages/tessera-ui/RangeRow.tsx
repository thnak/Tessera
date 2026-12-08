// SPDX-License-Identifier: MIT

// `RangeRow`, one week row of a `RangeMonth` grid (RangeMonth.tsx,
// docs/specs/components/RangeCalendar.md): seven `RangeDay`s. It exists because the code generator
// allows one list level per template (#1191): the weeks are the outer list in `RangeMonth`, the days
// the inner list here. `row` is the week index 0 to 5 and `lead` the blank cells before the 1st, so the
// row's first cell is day `row * 7 - lead + 1`; a row with no day of the month is hidden
// (`display: none`). Parts: `trc-row`.

import { RangeDay } from "./RangeDay";
import { useState } from "tessera";

export type RangeRowProps = {
  row: int;
  lead: int;
  dim: int;
  year: int;
  month: int;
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

export function RangeRow({
  row,
  lead,
  dim,
  year,
  month,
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
}: RangeRowProps) {
  const [cols, setCols] = useState<int[]>([0, 1, 2, 3, 4, 5, 6]);
  return (
    <View
      role="row"
      className="trc-row"
      style={{ display: row * 7 - lead + 1 <= dim ? "flex" : "none" }}
    >
      {cols.map((col) => (
        <RangeDay
          key={col}
          year={year}
          month={month}
          off={row * 7 + col - lead + 1}
          dim={dim}
          base={base}
          anchorN={anchorN}
          rs={rs}
          re={re}
          today={today}
          min={min}
          max={max}
          minDays={minDays}
          maxDays={maxDays}
          disabled={disabled}
          startLabel={startLabel}
          endLabel={endLabel}
          onSelect={onSelect}
          onHover={onHover}
        />
      ))}
    </View>
  );
}

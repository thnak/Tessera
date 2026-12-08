// SPDX-License-Identifier: MIT

// `YearPickerRow`, one row of three years of a `YearPicker` grid (YearPicker.tsx,
// docs/specs/components/YearPicker.md). The grid shows twelve years, the decade `dec` (a multiple of
// ten) plus the year before and the one after, in four rows; this row's years are `start + row * 3 + col`
// with `start` = `dec - 1`. The three columns are a small int list (one list level per template, the
// rows being the outer list in `YearPicker`), each a `YearPickerCell`. Parts: `typ-row`.

import { YearPickerCell } from "./YearPickerCell";
import { useState } from "tessera";

export type YearPickerRowProps = {
  row: int;
  start: int;
  dec: int;
  value: int;
  today: int;
  min: int;
  max: int;
  disabled: boolean;
  onSelect: (value: int) => void;
};

export function YearPickerRow({
  row,
  start,
  dec,
  value,
  today,
  min,
  max,
  disabled,
  onSelect,
}: YearPickerRowProps) {
  const [cols, setCols] = useState<int[]>([0, 1, 2]);
  return (
    <View role="row" className="typ-row">
      {cols.map((col) => (
        <YearPickerCell
          key={col}
          year={start + row * 3 + col}
          dec={dec}
          value={value}
          today={today}
          min={min}
          max={max}
          disabled={disabled}
          onSelect={onSelect}
        />
      ))}
    </View>
  );
}

// SPDX-License-Identifier: MIT

// `MonthPickerRow`, one row of three months of a `MonthPicker` grid (MonthPicker.tsx,
// docs/specs/components/MonthPicker.md). It exists because the code generator allows one list level per
// template (#1191): the four rows are the outer list in `MonthPicker` and the months the list here,
// each a `MonthPickerCell`. The names come from the caller's `monthNames` (no locale in the
// component); the row's months are names `row * 3` to `row * 3 + 2`, so the cell's key is
// `year * 100 + row * 3 + i + 1`. Parts: `tmp-row`.

import { MonthPickerCell } from "./MonthPickerCell";

export type MonthPickerRowProps = {
  row: int;
  year: int;
  monthNames: string[];
  value: int;
  today: int;
  min: int;
  max: int;
  disabled: boolean;
  onSelect: (value: int) => void;
};

export function MonthPickerRow({
  row,
  year,
  monthNames,
  value,
  today,
  min,
  max,
  disabled,
  onSelect,
}: MonthPickerRowProps) {
  return (
    <View role="row" className="tmp-row">
      {monthNames.slice(row * 3, row * 3 + 3).map((name, i) => (
        <MonthPickerCell
          key={name}
          name={name}
          year={year}
          ym={year * 100 + row * 3 + i + 1}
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

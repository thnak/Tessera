// SPDX-License-Identifier: MIT

// `YearPickerCell`, one year of a `YearPickerRow` (YearPickerRow.tsx,
// docs/specs/components/YearPicker.md). A `gridcell` holding a focusable `button` named by the year.
// `dec` is the shown decade start: a year before it or after `dec + 9` is dimmed (`typ-year-out`) but
// pickable. A year outside `min`/`max` (0 = unbounded) or a disabled picker is `aria-disabled` and
// never calls `onSelect`. Parts: `typ-cell`, `typ-year`, `typ-year-<state>`.

export type YearPickerCellProps = {
  year: int;
  dec: int;
  value: int;
  today: int;
  min: int;
  max: int;
  disabled: boolean;
  onSelect: (value: int) => void;
};

export function YearPickerCell({
  year,
  dec,
  value,
  today,
  min,
  max,
  disabled,
  onSelect,
}: YearPickerCellProps) {
  const out = disabled || (min > 0 && year < min) || (max > 0 && year > max);
  const selected = year === value;
  const isToday = year === today;
  const outside = year < dec || year > dec + 9;
  return (
    <View role="gridcell" aria-selected={selected} className="typ-cell">
      <View
        role="button"
        tabIndex={0}
        aria-label={`${year}`}
        aria-disabled={out}
        aria-current={isToday ? "date" : "false"}
        className={`typ-year ${selected ? "typ-year-selected" : "typ-year-plain"} ${isToday ? "typ-year-today" : "typ-year-other"} ${outside ? "typ-year-out" : "typ-year-in"} ${out ? "typ-year-disabled" : "typ-year-enabled"}`}
        onClick={() => !out && onSelect(year)}
      >
        <Text>{year}</Text>
      </View>
    </View>
  );
}

// SPDX-License-Identifier: MIT

// `MonthPickerCell`, one month of a `MonthPickerRow` (MonthPickerRow.tsx,
// docs/specs/components/MonthPicker.md). It exists so the cell derives its states once: `ym` is its
// `yyyymm` key (year * 100 + month), `name` the caller's month name. The cell is a `gridcell` holding
// a focusable `button` named "<name> <year>"; an out-of-range (`min`/`max`, 0 = unbounded) or
// disabled month is `aria-disabled` and never calls `onSelect`. Parts: `tmp-cell`, `tmp-month`,
// `tmp-month-<state>`.

export type MonthPickerCellProps = {
  name: string;
  year: int;
  ym: int;
  value: int;
  today: int;
  min: int;
  max: int;
  disabled: boolean;
  onSelect: (value: int) => void;
};

export function MonthPickerCell({
  name,
  year,
  ym,
  value,
  today,
  min,
  max,
  disabled,
  onSelect,
}: MonthPickerCellProps) {
  const out = disabled || (min > 0 && ym < min) || (max > 0 && ym > max);
  const selected = ym === value;
  const isToday = ym === today;
  return (
    <View role="gridcell" aria-selected={selected} className="tmp-cell">
      <View
        role="button"
        tabIndex={0}
        aria-label={`${name} ${year}`}
        aria-disabled={out}
        aria-current={isToday ? "date" : "false"}
        className={`tmp-month ${selected ? "tmp-month-selected" : "tmp-month-plain"} ${isToday ? "tmp-month-today" : "tmp-month-other"} ${out ? "tmp-month-disabled" : "tmp-month-enabled"}`}
        onClick={() => !out && onSelect(ym)}
      >
        <Text>{name}</Text>
      </View>
    </View>
  );
}

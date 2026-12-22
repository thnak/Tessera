// SPDX-License-Identifier: MIT

// `MonthGrid`, the month picker view of a `Calendar` (Calendar.tsx, docs/specs/components/Calendar.md):
// the twelve months of `year` as buttons in a wrapped grid of three columns. Pressing the title of a
// day grid shows it; picking a month calls `onSelect(month)` (1 to 12) and the Calendar returns to
// the day grid. A month outside `min`/`max` (compared as `yyyymm`) is `aria-disabled`; the month of
// `value` is selected (`aria-pressed`) and the month of `today` carries `aria-current="date"`. The
// names come from `monthNames` (a prop, so no locale in the component). The group is a
// `focusGroup="both"`, one Tab stop. Parts: `tcal-picker`, `tcal-pick`, `tcal-pick-<state>`.
import { KeyEvent } from "tessera";

export type MonthGridProps = {
  label: string;
  year: int;
  value: int;
  today: int;
  min: int;
  max: int;
  monthNames: string[];
  onSelect: (month: int) => void;
  onPage: (step: int) => void;
};

export function MonthGrid({
  label,
  year,
  value,
  today,
  min,
  max,
  monthNames,
  onSelect,
  onPage,
}: MonthGridProps) {
  return (
    <View
      role="group"
      aria-label={`${label} ${year}`}
      focusGroup="both"
      windowing="off"
      className="tcal-picker"
    >
      {monthNames.map((name, i) => (
        <View
          key={name}
          role="button"
          tabIndex={0}
          aria-pressed={value > 0 && toInt(floor(value / 100)) === year * 100 + i + 1}
          aria-current={today > 0 &&
            toInt(floor(today / 100)) === year * 100 + i + 1 ? "date" : "false"}
          aria-disabled={(min > 0 && year * 100 + i + 1 < toInt(floor(min / 100))) ||
            (max > 0 && year * 100 + i + 1 > toInt(floor(max / 100)))}
          className={`tcal-pick ${value > 0 && toInt(floor(value / 100)) === year * 100 + i + 1 ? "tcal-pick-selected" : "tcal-pick-plain"} ${today > 0 && toInt(floor(today / 100)) === year * 100 + i + 1 ? "tcal-pick-today" : "tcal-pick-other"} ${(min > 0 && year * 100 + i + 1 < toInt(floor(min / 100))) || (max > 0 && year * 100 + i + 1 > toInt(floor(max / 100))) ? "tcal-pick-disabled" : "tcal-pick-enabled"}`}
          onKeyDown={(e: KeyEvent) => {
            (e.key === "PageUp" || e.key === "PageDown") && e.preventDefault();
            e.key === "PageUp" && onPage(-1);
            e.key === "PageDown" && onPage(1);
          }}
          onClick={() =>
            !(
              (min > 0 && year * 100 + i + 1 < toInt(floor(min / 100))) ||
                (max > 0 && year * 100 + i + 1 > toInt(floor(max / 100)))
            ) &&
              onSelect(i + 1)}
        >
          <Text>{name}</Text>
        </View>
      ))}
    </View>
  );
}

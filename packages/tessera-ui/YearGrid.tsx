// SPDX-License-Identifier: MIT

// `YearGrid`, the year picker view of a `Calendar` (Calendar.tsx, docs/specs/components/Calendar.md):
// a page of twelve years `first` to `first + 11` as buttons in a wrapped grid of three columns (the
// Calendar pages by twelve with its header buttons). Picking a year calls `onSelect(year)` and the
// Calendar shows that year's month grid. A year outside `min`/`max` is `aria-disabled`; the year of
// `value` is selected (`aria-pressed`) and the year of `today` carries `aria-current="date"`. The
// group is a `focusGroup="both"`, one Tab stop. Parts: `tcal-picker`, `tcal-pick`,
// `tcal-pick-<state>`.

import { KeyEvent } from "tessera";

export type YearGridProps = {
  label: string;
  first: int;
  value: int;
  today: int;
  min: int;
  max: int;
  onSelect: (year: int) => void;
  offsets: int[];
  onPage: (step: int) => void;
};

export function YearGrid({
  label,
  first,
  value,
  today,
  min,
  max,
  onSelect,
  offsets,
  onPage,
}: YearGridProps) {
  return (
    <View
      role="group"
      aria-label={`${label} ${first}-${first + 11}`}
      focusGroup="both"
      windowing="off"
      className="tcal-picker"
    >
      {offsets.map((n, i) => (
        <View
          key={n}
          role="button"
          tabIndex={0}
          aria-pressed={value > 0 && toInt(floor(value / 10000)) === first + i}
          aria-current={today > 0 && toInt(floor(today / 10000)) === first + i ? "date" : "false"}
          aria-disabled={(min > 0 && first + i < toInt(floor(min / 10000))) ||
            (max > 0 && first + i > toInt(floor(max / 10000)))}
          className={`tcal-pick ${value > 0 && toInt(floor(value / 10000)) === first + i ? "tcal-pick-selected" : "tcal-pick-plain"} ${today > 0 && toInt(floor(today / 10000)) === first + i ? "tcal-pick-today" : "tcal-pick-other"} ${(min > 0 && first + i < toInt(floor(min / 10000))) || (max > 0 && first + i > toInt(floor(max / 10000))) ? "tcal-pick-disabled" : "tcal-pick-enabled"}`}
          onKeyDown={(e: KeyEvent) => {
            (e.key === "PageUp" || e.key === "PageDown") && e.preventDefault();
            e.key === "PageUp" && onPage(-1);
            e.key === "PageDown" && onPage(1);
          }}
          onClick={() =>
            !(
              (min > 0 && first + i < toInt(floor(min / 10000))) ||
                (max > 0 && first + i > toInt(floor(max / 10000)))
            ) &&
              onSelect(first + i)}
        >
          <Text>{first + i}</Text>
        </View>
      ))}
    </View>
  );
}

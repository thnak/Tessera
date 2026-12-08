// SPDX-License-Identifier: MIT

// `AgendaDay`, one cell of an `AgendaCalendar` month grid (AgendaCalendar.tsx,
// docs/specs/components/AgendaCalendar.md). Same cell contract as `CalendarDay` (the caller passes `off`,
// the day number counted from the 1st; the cell derives its `yyyymmdd` key, month membership, selected,
// today and range states, and an outside cell is an empty hidden gridcell) plus up to `maxDots` event
// dots: `eventDays` and `eventKinds` are parallel lists, one entry per event, and the cell draws a dot
// for the first `maxDots` entries whose day is its key (an `AgendaDot` each; the cell materializes
// dots only when it has an event (the list is sliced to empty otherwise, as `.map` cannot follow `&&`), so a quiet month costs no dot nodes). The button is named by the ISO
// date and, when it has events, the count and `eventsLabel` ("2026-12-08, 2 events"), so a dot is never
// the only carrier. Parts: `tag-cell`, `tag-day`, `tag-day-<state>`, `tag-num`, `tag-dots`.

import { AgendaDot } from "./AgendaDot";

export type AgendaDayProps = {
  year: int;
  month: int;
  off: int;
  dim: int;
  value: int;
  today: int;
  min: int;
  max: int;
  disabled: boolean;
  eventDays: int[];
  eventKinds: int[];
  maxDots: int;
  eventsLabel: string;
  onSelect: (value: int) => void;
};

export function AgendaDay({
  year,
  month,
  off,
  dim,
  value,
  today,
  min,
  max,
  disabled,
  eventDays,
  eventKinds,
  maxDots,
  eventsLabel,
  onSelect,
}: AgendaDayProps) {
  const inMonth = off >= 1 && off <= dim;
  const key = year * 10000 + month * 100 + off;
  const out = disabled || (min > 0 && key < min) || (max > 0 && key > max);
  const selected = inMonth && key === value;
  const isToday = inMonth && key === today;
  const count = inMonth ? length(eventDays.filter((d) => d === key)) : 0;
  return (
    <View
      role="gridcell"
      aria-selected={selected}
      aria-hidden={!inMonth}
      className={`tag-cell ${inMonth ? "tag-cell-in" : "tag-cell-out"}`}
    >
      {inMonth && (
        <View
          role="button"
          tabIndex={0}
          aria-label={`${year}-${month < 10 ? "0" : ""}${month}-${off < 10 ? "0" : ""}${off}${count > 0 ? ", " + count + " " + eventsLabel : ""}`}
          aria-disabled={out}
          aria-current={isToday ? "date" : "false"}
          className={`tag-day ${selected ? "tag-day-selected" : "tag-day-plain"} ${isToday ? "tag-day-today" : "tag-day-other"} ${out ? "tag-day-disabled" : "tag-day-enabled"}`}
          onClick={() => !out && onSelect(key)}
        >
          <Text className="tag-num">{off}</Text>
          <View aria-hidden={true} className="tag-dots">
            {eventDays.slice(0, count > 0 ? length(eventDays) : 0).map((d, i) => (
              <AgendaDot
                key={i}
                at={i}
                kinds={eventKinds}
                show={d === key && length(eventDays.slice(0, i).filter((x) => x === key)) < maxDots}
              />
            ))}
          </View>
        </View>
      )}
    </View>
  );
}

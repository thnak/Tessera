// SPDX-License-Identifier: MIT

// `AgendaRow`, one week row of an `AgendaCalendar` (AgendaCalendar.tsx,
// docs/specs/components/AgendaCalendar.md): seven `AgendaDay`s. Same shape as `CalendarRow`: `row` is the
// week index 0 to 5, `lead` the blank cells before the 1st, so the first cell is day
// `row * 7 - lead + 1`; a row with no day of the month is hidden. The event lists pass through to the
// cells. Parts: `tag-row`.

import { AgendaDay } from "./AgendaDay";
import { useState } from "tessera";

export type AgendaRowProps = {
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
  eventDays: int[];
  eventKinds: int[];
  maxDots: int;
  eventsLabel: string;
  onSelect: (value: int) => void;
};

export function AgendaRow({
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
  eventDays,
  eventKinds,
  maxDots,
  eventsLabel,
  onSelect,
}: AgendaRowProps) {
  const [cols, setCols] = useState<int[]>([0, 1, 2, 3, 4, 5, 6]);
  return (
    <View
      role="row"
      className="tag-row"
      style={{ display: row * 7 - lead + 1 <= dim ? "flex" : "none" }}
    >
      {cols.map((col) => (
        <AgendaDay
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
          eventDays={eventDays}
          eventKinds={eventKinds}
          maxDots={maxDots}
          eventsLabel={eventsLabel}
          onSelect={onSelect}
        />
      ))}
    </View>
  );
}

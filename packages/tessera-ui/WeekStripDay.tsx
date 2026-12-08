// SPDX-License-Identifier: MIT

// `WeekStripDay`, one day of a `WeekStrip` (WeekStrip.tsx, docs/specs/components/WeekStrip.md). The
// caller passes the day as `day`, a day number counted from 1970-01-01 (the same count as
// `DateOnly::days_since_epoch()`), so the cell decodes its own year, month and day with the integer
// civil-from-days method (floor and multiply only: the code generator has no `%` yet; `week_strip_math`
// proves it against `tessera::time`) and its weekday as `(day + 4) mod 7` (Sunday = 0). It shows the
// weekday name from the caller's `weekdays` (Sunday first) over the day of the month, and is a
// focusable `button` named by the ISO date `yyyy-mm-dd` (locale-neutral), `aria-pressed` when it is the
// value, `aria-current="date"` when it is `today` (`yyyymmdd`). A day outside `min`/`max` (0 = unbounded)
// or a disabled strip is `aria-disabled` and never calls `onSelect`. Parts: `twk-day`,
// `twk-day-<state>`, `twk-weekday`, `twk-num`.

export type WeekStripDayProps = {
  day: int;
  value: int;
  today: int;
  min: int;
  max: int;
  weekdays: string[];
  disabled: boolean;
  onSelect: (value: int) => void;
};

export function WeekStripDay({
  day,
  value,
  today,
  min,
  max,
  weekdays,
  disabled,
  onSelect,
}: WeekStripDayProps) {
  const cz = day + 719468;
  const cera = toInt(floor(cz / 146097));
  const cdoe = cz - cera * 146097;
  const cyoe = toInt(
    floor(
      (
        cdoe - toInt(floor(cdoe / 1460)) + toInt(floor(cdoe / 36524)) - toInt(floor(cdoe / 146096))
      ) / 365
    )
  );
  const cdoy = cdoe - (365 * cyoe + toInt(floor(cyoe / 4)) - toInt(floor(cyoe / 100)));
  const cmp = toInt(floor((5 * cdoy + 2) / 153));
  const cd = cdoy - toInt(floor((153 * cmp + 2) / 5)) + 1;
  const cm = cmp < 10 ? cmp + 3 : cmp - 9;
  const cy = cyoe + cera * 400 + (cm < 3 ? 1 : 0);
  const key = cy * 10000 + cm * 100 + cd;
  const wdow = (day + 4) - 7 * toInt(floor((day + 4) / 7));
  const out = disabled || (min > 0 && key < min) || (max > 0 && key > max);
  const selected = key === value;
  const isToday = key === today;
  return (
    <View
      role="button"
      tabIndex={0}
      aria-label={`${cy}-${cm < 10 ? "0" : ""}${cm}-${cd < 10 ? "0" : ""}${cd}`}
      aria-pressed={selected}
      aria-disabled={out}
      aria-current={isToday ? "date" : "false"}
      className={`twk-day ${selected ? "twk-day-selected" : "twk-day-plain"} ${isToday ? "twk-day-today" : "twk-day-other"} ${out ? "twk-day-disabled" : "twk-day-enabled"}`}
      onClick={() => !out && onSelect(key)}
    >
      {weekdays.slice(wdow, wdow + 1).map((name) => (
        <Text key={name} className="twk-weekday">{name}</Text>
      ))}
      <Text className="twk-num">{cd}</Text>
    </View>
  );
}

// SPDX-License-Identifier: MIT

// `HeatmapCell`, one day of a `HeatmapCalendar` (HeatmapCalendar.tsx,
// docs/specs/components/HeatmapCalendar.md). `day` is its day number counted from 1970-01-01 (the
// `DateOnly::days_since_epoch()` count); the cell decodes its ISO date with the integer civil-from-days
// method (floor and multiply only, no `%` in the code generator yet; proved against `tessera::time`
// by `date_views_math`) and is an `img` named "yyyy-mm-dd: <level>", so a reader needs no tooltip.
// `level` is clamped to 0..4 and picks the `thm-l<n>` paint step. The cell is not interactive (V1).
// Parts: `thm-cell`, `thm-l0` to `thm-l4`.

export type HeatmapCellProps = { day: int; level: int };

export function HeatmapCell({ day, level }: HeatmapCellProps) {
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
  return (
    <View
      role="img"
      aria-label={`${cy}-${cm < 10 ? "0" : ""}${cm}-${cd < 10 ? "0" : ""}${cd}: ${level}`}
      className={`thm-cell thm-l${clamp(level, 0, 4)}`}
    ></View>
  );
}

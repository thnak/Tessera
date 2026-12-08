// SPDX-License-Identifier: MIT

// `HeatmapColumn`, one week (column) of a `HeatmapCalendar` (HeatmapCalendar.tsx,
// docs/specs/components/HeatmapCalendar.md). It exists because the code generator allows one list
// level per template (#1191): the up to 53 weeks are the outer list in `HeatmapCalendar` and the
// seven days the list here. `col` is the week index, `lead` the blank slots before the first day
// (the first column holds `lead` blanks, so the first value sits in the row of its weekday), `start`
// the first day's number counted from 1970-01-01, `total` the number of values, and `levels` this
// column's slice of the values (at most seven). The header cell shows the month name of the
// caller's `monthNames` when the column holds the 1st of a month (the last day's day of month is 1
// to 7), only while the column has values. Parts: `thm-col`, `thm-colhead`, `thm-month`,
// `thm-blank`.

import { HeatmapCell } from "./HeatmapCell";
import { useState } from "tessera";

export type HeatmapColumnProps = {
  col: int;
  lead: int;
  start: int;
  total: int;
  levels: int[];
  monthNames: string[];
  showMonths: boolean;
};

export function HeatmapColumn({
  col,
  lead,
  start,
  total,
  levels,
  monthNames,
  showMonths,
}: HeatmapColumnProps) {
  const [pads, setPads] = useState<int[]>([0, 1, 2, 3, 4, 5, 6]);
  const base = start + col * 7 - lead;
  const lz = base + 6 + 719468;
  const lera = toInt(floor(lz / 146097));
  const ldoe = lz - lera * 146097;
  const lyoe = toInt(
    floor(
      (
        ldoe - toInt(floor(ldoe / 1460)) + toInt(floor(ldoe / 36524)) - toInt(floor(ldoe / 146096))
      ) / 365
    )
  );
  const ldoy = ldoe - (365 * lyoe + toInt(floor(lyoe / 4)) - toInt(floor(lyoe / 100)));
  const lmp = toInt(floor((5 * ldoy + 2) / 153));
  const ld = ldoy - toInt(floor((153 * lmp + 2) / 5)) + 1;
  const lm = lmp < 10 ? lmp + 3 : lmp - 9;
  const ly = lyoe + lera * 400 + (lm < 3 ? 1 : 0);
  return (
    <View role="presentation" className="thm-col">
      <View aria-hidden={true} className="thm-colhead">
        {monthNames.slice(
          showMonths && ld <= 7 && col * 7 - lead < total ? lm - 1 : 0,
          showMonths && ld <= 7 && col * 7 - lead < total ? lm : 0
        ).map((name) => <Text key={name} className="thm-month">{name}</Text>)}
      </View>
      {pads.slice(0, col === 0 ? lead : 0).map((p) => (
        <View key={p} aria-hidden={true} className="thm-cell thm-blank"></View>
      ))}
      {levels.map((level, i) => (
        <HeatmapCell key={i} day={base + (col === 0 ? lead : 0) + i} level={level} />
      ))}
    </View>
  );
}

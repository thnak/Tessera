// SPDX-License-Identifier: MIT

// `HeatmapCalendar`, a contribution-style activity grid of the Instrument library
// (docs/specs/components/HeatmapCalendar.md): weeks are columns (at most 53), the seven weekdays are
// rows, and each day is a small square painted by its level 0 to 4. `levels` is an `int[]` aligned to
// `start` (`yyyymmdd`, the first day): `levels[0]` is `start`, `levels[1]` the next day, and so on; the
// first column holds the blanks before `start` so each value sits in the row of its weekday for
// `firstDay` (0 Sunday to 6, default 1 Monday). Values beyond `weeks` * 7 minus the lead are ignored
// and a level outside 0..4 is clamped. A date is an `int` key `yyyymmdd` because the component subset
// has no date type; the day arithmetic is the `DateOnly` day count (floor and multiply only).
//
// Tooltip-free accessibility: the grid is a `group` named `label` and every day is an `img` named
// "yyyy-mm-dd: <level>" (HeatmapCell). The weekday and month labels and the legend are decoration
// (`aria-hidden` for the labels; the legend is a named group) with names from the `weekdays` (Sunday
// first), `monthNames` and `lessLabel`/`moreLabel`/`legendLabel` props, so the component holds no locale.
// The grid scrolls in an `<Scroll axis="x">` when the parent is narrower. V1 is read-only: no
// selection or focus. Columns are the `HeatmapColumn` component, each with a `HeatmapCell` list, and
// `windowing="off"` because the columns keep state. Parts: `thm`, `thm-scroll`, `thm-body`, `thm-weekdays`,
// `thm-wd`, `thm-grid`, `thm-legend`, `thm-legend-text`, plus the column's and the cell's.

import { HeatmapColumn } from "./HeatmapColumn";
import { useState } from "tessera";

export type HeatmapCalendarProps = {
  label: string;
  start: int;
  levels: int[];
  weeks?: int;
  firstDay?: int;
  weekdays?: string[];
  monthNames?: string[];
  showWeekdays?: boolean;
  showMonths?: boolean;
  showLegend?: boolean;
  legendLabel?: string;
  lessLabel?: string;
  moreLabel?: string;
};

export function HeatmapCalendar({
  label,
  start,
  levels,
  weeks = 53,
  firstDay = 1,
  weekdays = ["Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"],
  monthNames = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"],
  showWeekdays = true,
  showMonths = true,
  showLegend = true,
  legendLabel = "Legend",
  lessLabel = "Less",
  moreLabel = "More",
}: HeatmapCalendarProps) {
  const qy0 = toInt(floor(start / 10000));
  const qm0 = toInt(floor((start - qy0 * 10000) / 100));
  const qd0 = start - qy0 * 10000 - qm0 * 100;
  const qcy = qm0 < 3 ? qy0 - 1 : qy0;
  const qera = toInt(floor(qcy / 400));
  const qyoe = qcy - qera * 400;
  const qdoy = toInt(floor((153 * (qm0 > 2 ? qm0 - 3 : qm0 + 9) + 2) / 5)) + qd0 - 1;
  const qnum = qera * 146097 + qyoe * 365 + toInt(floor(qyoe / 4)) - toInt(
    floor(qyoe / 100)
  ) + qdoy - 719468;
  const first = clamp(firstDay, 0, 6);
  const qdow = (qnum + 4) - 7 * toInt(floor((qnum + 4) / 7));
  const lead = qdow - first + 7 - 7 * toInt(floor((qdow - first + 7) / 7));
  const w = clamp(weeks, 1, 53);
  const total = length(levels);
  const [cols, setCols] = useState<int[]>([
    0,
    1,
    2,
    3,
    4,
    5,
    6,
    7,
    8,
    9,
    10,
    11,
    12,
    13,
    14,
    15,
    16,
    17,
    18,
    19,
    20,
    21,
    22,
    23,
    24,
    25,
    26,
    27,
    28,
    29,
    30,
    31,
    32,
    33,
    34,
    35,
    36,
    37,
    38,
    39,
    40,
    41,
    42,
    43,
    44,
    45,
    46,
    47,
    48,
    49,
    50,
    51,
    52,
  ]);
  const [steps, setSteps] = useState<int[]>([0, 1, 2, 3, 4]);
  return (
    <View role="group" aria-label={label} className="thm">
      <Scroll axis="x" className="thm-scroll">
        <View className="thm-body">
          {showWeekdays && (
            <View aria-hidden={true} className="thm-weekdays">
              <View className="thm-colhead"></View>
              {weekdays.slice(first, 7).map((d) => (
                <View key={d} className="thm-wd"><Text>{d}</Text></View>
              ))}
              {weekdays.slice(0, first).map((d) => (
                <View key={d} className="thm-wd"><Text>{d}</Text></View>
              ))}
            </View>
          )}
          <View windowing="off" className="thm-grid">
            {cols.slice(0, w).map((c) => (
              <HeatmapColumn
                key={c}
                col={c}
                lead={lead}
                start={qnum}
                total={total}
                levels={levels.slice(clamp(c * 7 - lead, 0, 371), c * 7 - lead + 7)}
                monthNames={monthNames}
                showMonths={showMonths}
              />
            ))}
          </View>
        </View>
      </Scroll>
      {showLegend && (
        <View role="group" aria-label={legendLabel} className="thm-legend">
          <Text className="thm-legend-text">{lessLabel}</Text>
          {steps.map((s) => (
            <View key={s} aria-hidden={true} className={`thm-cell thm-l${s}`}></View>
          ))}
          <Text className="thm-legend-text">{moreLabel}</Text>
        </View>
      )}
    </View>
  );
}

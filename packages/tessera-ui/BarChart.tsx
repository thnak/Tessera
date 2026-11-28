// SPDX-License-Identifier: MIT

// `BarChart` and `Bar`, the first data chart of the Instrument library (issue #1076). Bars are
// axis-aligned boxes, so they stay on the box path (chart-node-v1 section 11: bars and markers use
// `fill_rect`, not a path). The value axis and grid are the shared parts `ChartAxisY` and
// `ChartGrid`. Heights are flex-grow shares of one value range, like `ProgressBar`, so nothing is
// measured: a `Bar` is a rest plus a fill of `value` and `max - value` parts.
//
// `max` is an integer and defaults to 100 on both: **a `Bar`'s `max` must equal its chart's** (there
// is no context to carry it; a mismatch scales that bar against the wrong range). The value axis
// starts at 0. `series` (1 to 4) picks the theme color, shared with `LegendItem`. Parts:
// `tbarchart`, `tchart-body`, `tchart-plot`, `tbarchart-bars`, `tbar`, `tbar-column`, `tbar-rest`,
// `tbar-fill`, `tbar-label` from `chart.css`.
//
// Accessibility: the chart is a `group` named by `label`; each bar is an `img` named
// "<label>: <value>", so a screen reader gets every data point and the drawn heights add nothing the
// text lacks. The axis and grid are hidden.

import { Children } from "tessera";
import { ChartAxisY } from "./ChartAxisY";
import { ChartGrid } from "./ChartGrid";

export type BarChartProps = { label: string; max?: int; children: Children };

export function BarChart({ label, max = 100, children }: BarChartProps) {
  return (
    <View role="group" aria-label={label} className="tbarchart">
      <View className="tchart-body">
        <ChartAxisY min={0} max={max} />
        <View className="tchart-plot">
          <ChartGrid />
          <View className="tbarchart-bars">{children}</View>
        </View>
      </View>
    </View>
  );
}

export type BarProps = { label: string; value?: int; max?: int; series?: int };

export function Bar({ label, value = 0, max = 100, series = 1 }: BarProps) {
  return (
    <View role="img" aria-label={`${label}: ${value}`} className="tbar">
      <View className="tbar-column">
        <View className="tbar-rest" style={{ flexGrow: clamp(max - value, 0, max) }}></View>
        <View
          className={`tbar-fill tchart-s${series}`}
          style={{ flexGrow: clamp(value, 0, max) }}
        ></View>
      </View>
      <Text className="tbar-label">{label}</Text>
    </View>
  );
}

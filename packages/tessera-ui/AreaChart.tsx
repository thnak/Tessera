// SPDX-License-Identifier: MIT

// `AreaChart`, the streaming area chart of the Instrument library (issue #1110). Like `LineChart` it
// draws nothing itself: the subset has no dynamic path, so the plot holds one empty surface box
// (`id`) that a `ChartSurface` fills at run time. Developer C++ creates the surface with
// `ChartSurface::make_area` (the line raster plus a fill under the polyline; `series()` is the
// `ChartSeriesRing` it appends to) and registers it with the app's `ChartSurfaceHost` through
// `attach_by_id(root, id, surface)`. Until a surface is attached the box is empty.
//
// `id` must be unique in the scene and non-empty to be attachable. `min` and `max` are floats that
// only label the value axis: they must equal the value range of the surface's `LineChartConfig`
// (integer literals widen, so `min={0} max={100}` keeps working).
// Parts: `tareachart`, `tchart-body`, `tchart-plot`, `tchart-surface` from `chart.css`.
//
// Accessibility: the chart is a `group` named by `label`; the surface box becomes an `img` whose name
// and value text the host sets from the series. The axis and grid are hidden.

import { ChartAxisY } from "./ChartAxisY";
import { ChartGrid } from "./ChartGrid";

export type AreaChartProps = { label: string; id: string; min?: double; max?: double };

export function AreaChart({ label, id, min = 0, max = 100 }: AreaChartProps) {
  return (
    <View role="group" aria-label={label} className="tareachart">
      <View className="tchart-body">
        <ChartAxisY min={min} max={max} />
        <View className="tchart-plot">
          <ChartGrid />
          <View id={id} role="img" aria-label={label} className="tchart-surface"></View>
        </View>
      </View>
    </View>
  );
}

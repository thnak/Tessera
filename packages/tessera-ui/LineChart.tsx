// SPDX-License-Identifier: MIT

// `LineChart`, the streaming line chart of the Instrument library (issues #1087, #1097). The line is
// not drawn by TSX: the subset has no dynamic path, so the plot holds one empty surface box (`id`)
// that a `ChartSurface` fills at run time. Developer C++ creates the surface (`ChartSurface::make_line`,
// whose `series()` is the `ChartSeriesRing` it appends to) and registers it with the app's
// `ChartSurfaceHost` through `attach_by_id(root, id, surface)`; the host updates it per frame, paints
// it into the box, re-syncs its accessibility text and restores it after a device loss. Until a
// surface is attached the box is empty.
//
// `id` must be unique in the scene and non-empty to be attachable. `min` and `max` are floats that
// only label the value axis (like `BarChart`): they must equal the value range of the surface's
// `LineChartConfig` (whose `value_min`/`value_max` are already `float`). Integer literals widen,
// so `min={0} max={1000}` keeps working and labels exactly as before. The surface box fills the
// plot above the label line; size the raster to it.
// Parts: `tlinechart`, `tchart-body`, `tchart-plot`, `tchart-surface` from `chart.css`.
//
// Accessibility: the chart is a `group` named by `label`; the surface box becomes an `img` whose name
// and value text the host sets from the series. The axis and grid are hidden.

import { ChartAxisY } from "./ChartAxisY";
import { ChartGrid } from "./ChartGrid";

export type LineChartProps = { label: string; id: string; min?: double; max?: double };

export function LineChart({ label, id, min = 0, max = 100 }: LineChartProps) {
  return (
    <View role="group" aria-label={label} className="tlinechart">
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

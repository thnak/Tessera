// SPDX-License-Identifier: MIT

// `PieChart`, the share chart of the Instrument library (issue #1076). Like `LineChart` it draws
// nothing itself: the subset has no dynamic path, so the component holds one empty surface box
// (`id`) that a `ChartSurface` fills at run time. Developer C++ creates the surface with
// `ChartSurface::make_pie` (a `PieChartConfig` with one colour and label per slice; a slice's value
// is set with `set_value(i, v)`) and registers it with the app's `ChartSurfaceHost` through
// `attach_by_id(root, id, surface)`. Until a surface is attached the box is empty.
//
// `id` must be unique in the scene and non-empty to be attachable. Size the raster to the 160 px
// square box. Parts: `tpiechart`, `tpie-surface` from `chart.css`.
//
// Accessibility: the chart is a `group` named by `label`; the surface box becomes an `img` whose
// name and value text (every slice's name, value and share) the host sets from the surface.

export type PieChartProps = { label: string; id: string };

export function PieChart({ label, id }: PieChartProps) {
  return (
    <View role="group" aria-label={label} className="tpiechart">
      <View id={id} role="img" aria-label={label} className="tpie-surface"></View>
    </View>
  );
}

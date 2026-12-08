// SPDX-License-Identifier: MIT

// `Chart`, the options-object chart of the Instrument library (docs/design/chart-options-api.md).
// The author-facing model is ApexCharts' `<Chart type options series />`; the subset cannot carry
// that object, and it cannot draw a dynamic path either, so the component is the frame plus ONE
// empty surface box (`id`) that a `ChartSurface` fills at run time. The chart's type, series and
// options are a C++ `ChartSpec` (chart_options.hpp) in the developer-owned class (ADR-040): it
// creates the surface with `ChartSurface::make_options` (bar, scatter, bubble; the spec is
// validated and bad options are diagnostics, not a crash) and registers it with the app's
// `ChartSurfaceHost` through `attach_by_id(root, id, surface)`. `surface.set_spec(next)` swaps the
// data or options. Until a surface is attached the box is empty.
//
// `id` must be unique in the scene and non-empty to be attachable. The surface box is 360 by 220
// px; size the `OptionsChartConfig` to it. Parts: `tchartx`, `tchartx-surface` from `chart.css`.
//
// Accessibility: the chart is a `group` named by `label`; the surface box becomes an `img` whose
// name is `label` and whose value text lists every series with its per-point values, set by the
// host from the spec.

export type ChartProps = { label: string; id: string };

export function Chart({ label, id }: ChartProps) {
  return (
    <View role="group" aria-label={label} className="tchartx">
      <View id={id} role="img" aria-label={label} className="tchartx-surface"></View>
    </View>
  );
}

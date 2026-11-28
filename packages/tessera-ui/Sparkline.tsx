// SPDX-License-Identifier: MIT

// `Sparkline`, the axis-less trend of the Instrument library (issues #1087, #1097): an `img` box
// that a `ChartSurface` made with `make_sparkline` fills at run time (see `LineChart` for the
// attach flow: `ChartSurfaceHost::attach_by_id`). The box is 120 by 32 px by default; set the
// raster to the box size. Until a surface is attached it is empty.
//
// Accessibility: an `img` named by `label`; the host adds the value text (latest, range, count).
// Part: `tspark` from `chart.css`.

export type SparklineProps = { label: string; id: string };

export function Sparkline({ label, id }: SparklineProps) {
  return <View id={id} role="img" aria-label={label} className="tspark"></View>;
}

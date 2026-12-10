// SPDX-License-Identifier: MIT

// `ChartSwatch`, the series color chip of the Instrument chart parts (docs/specs/components/
// ChartSwatch.md, catalogue data-visualization.md). It is the swatch of `LegendItem` as a component
// of its own, for a caller that lays out a legend, a table key or a tooltip row itself. `series`
// (1 to 4) picks the same four theme colors the charts use, so a swatch and its chart agree by
// construction. Parts: `tchart-swatch`, `tchart-s<series>` from `chart.css`.
//
// Accessibility: the swatch is a hidden `presentation` box. Color alone never carries the meaning, so
// the caller always puts the series name in text beside it.

export type ChartSwatchProps = { series?: int };

export function ChartSwatch({ series = 1 }: ChartSwatchProps) {
  return (
    <View
      role="presentation"
      aria-hidden={true}
      className={`tchart-swatch tchart-s${series}`}
    ></View>
  );
}

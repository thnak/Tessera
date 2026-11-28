// SPDX-License-Identifier: MIT

// `ChartLegend` and `LegendItem`, the shared legend of the Instrument chart parts (issue #1076).
// A legend is a row of items; each item is a color swatch and the series name. `series` (1 to 4) picks
// the swatch from the same four theme colors the charts use, so a legend and its chart agree by
// construction. Parts: `tchart-legend`, `tchart-legend-item`, `tchart-swatch`, `tchart-s<series>`
// from `chart.css`.
//
// Accessibility: the legend is a `group` named "Legend"; each item is read as its series name. The
// swatch is a hidden `presentation` box: color alone never carries the meaning.

import { Children } from "tessera";

export type ChartLegendProps = { children: Children };

export function ChartLegend({ children }: ChartLegendProps) {
  return <View role="group" aria-label="Legend" className="tchart-legend">{children}</View>;
}

export type LegendItemProps = { label: string; series?: int };

export function LegendItem({ label, series = 1 }: LegendItemProps) {
  return (
    <View className="tchart-legend-item">
      <View
        role="presentation"
        aria-hidden={true}
        className={`tchart-swatch tchart-s${series}`}
      ></View>
      <Text>{label}</Text>
    </View>
  );
}

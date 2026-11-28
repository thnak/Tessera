// SPDX-License-Identifier: MIT

// `ChartGrid`, the horizontal grid of the Instrument chart parts (issue #1076, chart-node-v1
// section 11: axis, grid and legend are written once and shared by every chart). It draws five
// hairlines at 0, 25, 50, 75 and 100 percent of the plot height, the same five positions as the
// ticks of `ChartAxisY`, and fills its parent plot (the parent is positioned). Parts: `tchart-grid`
// and `tchart-gridline` from `chart.css`.
//
// Accessibility: purely visual, a hidden `presentation` box.

export function ChartGrid() {
  return (
    <View role="presentation" aria-hidden={true} className="tchart-grid">
      <View className="tchart-gridline"></View>
      <View className="tchart-gridline"></View>
      <View className="tchart-gridline"></View>
      <View className="tchart-gridline"></View>
      <View className="tchart-gridline"></View>
    </View>
  );
}

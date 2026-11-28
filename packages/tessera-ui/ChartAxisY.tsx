// SPDX-License-Identifier: MIT

// `ChartAxisY`, the value axis of the Instrument chart parts (issue #1076). It prints five tick
// labels, `max` at the top down to `min` at the bottom, at the same five positions as the lines of
// `ChartGrid`. `min` and `max` are integers; the quarter ticks use integer division, so choose a
// range divisible by four for exact labels. Parts: `tchart-axis-y` and `tchart-tick` from `chart.css`.
//
// Accessibility: the values are in the chart's own accessible name and in each data point, so the
// axis is a hidden `presentation` box.

export type ChartAxisYProps = { min?: int; max?: int };

export function ChartAxisY({ min = 0, max = 100 }: ChartAxisYProps) {
  return (
    <View role="presentation" aria-hidden={true} className="tchart-axis-y">
      <Text className="tchart-tick">{max}</Text>
      <Text className="tchart-tick">{min + ((max - min) * 3) / 4}</Text>
      <Text className="tchart-tick">{min + (max - min) / 2}</Text>
      <Text className="tchart-tick">{min + (max - min) / 4}</Text>
      <Text className="tchart-tick">{min}</Text>
    </View>
  );
}

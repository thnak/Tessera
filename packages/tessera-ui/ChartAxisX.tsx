// SPDX-License-Identifier: MIT

// `ChartAxisX`, the category or time axis of the Instrument chart parts (issue #1076). It prints up
// to three labels, `start` at the left edge, `mid` in the middle and `end` at the right edge, under
// the plot; an empty label keeps its slot so the others do not move. Parts: `tchart-axis-x` and
// `tchart-xlabel` from `chart.css`.
//
// Accessibility: a hidden `presentation` box; the labels belong to the data points.

export type ChartAxisXProps = { start?: string; mid?: string; end?: string };

export function ChartAxisX({ start = "", mid = "", end = "" }: ChartAxisXProps) {
  return (
    <View role="presentation" aria-hidden={true} className="tchart-axis-x">
      <Text className="tchart-xlabel">{start}</Text>
      <Text className="tchart-xlabel">{mid}</Text>
      <Text className="tchart-xlabel">{end}</Text>
    </View>
  );
}

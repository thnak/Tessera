// SPDX-License-Identifier: MIT

// `ChartErrorBar`, one value with its uncertainty range, the error-bar mark of the Instrument chart
// parts (docs/specs/components/ChartErrorBar.md). Like `Bar`, nothing is measured: the column is a
// stack of flex-grow shares of one value range, a gap above `upper`, a cap, the stem from `upper`
// down to `lower`, a cap, and a gap below `lower`. Place it in the plot of a `BarChart`-sized host
// whose axis is `min` to `max`: **`min` and `max` must equal the host's range** (no context carries
// them). All values are integers; `lower` and `upper` are clamped into the range and `upper` is
// raised to `lower` when smaller. Parts: `tcerr`, `tcerr-column`, `tcerr-gap`, `tcerr-cap`,
// `tcerr-stem`, `tcerr-label` from `chart-marks.css`.
//
// Accessibility: an `img` named "<label>: <value>, <lower> to <upper>", so a screen reader gets the
// range the drawn whisker shows.

export type ChartErrorBarProps = {
  label: string;
  value?: int;
  lower?: int;
  upper?: int;
  min?: int;
  max?: int;
  series?: int;
};

export function ChartErrorBar({
  label,
  value = 50,
  lower = 40,
  upper = 60,
  min = 0,
  max = 100,
  series = 1,
}: ChartErrorBarProps) {
  const lo = clamp(lower, min, max);
  const hi = clamp(upper < lo ? lo : upper, min, max);
  return (
    <View
      role="img"
      aria-label={`${label}: ${value}, ${lo} to ${hi}`}
      className="tcerr"
    >
      <View className="tcerr-column">
        <View className="tcerr-gap" style={{ flexGrow: max - hi }}></View>
        <View className={`tcerr-cap tchart-s${series}`}></View>
        <View className={`tcerr-stem tchart-s${series}`} style={{ flexGrow: hi - lo }}></View>
        <View className={`tcerr-cap tchart-s${series}`}></View>
        <View className="tcerr-gap" style={{ flexGrow: lo - min }}></View>
      </View>
      <Text className="tcerr-label">{label}</Text>
    </View>
  );
}

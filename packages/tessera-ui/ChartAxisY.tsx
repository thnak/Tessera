// SPDX-License-Identifier: MIT

// `ChartAxisY`, the value axis of the Instrument chart parts (issue #1076). It prints five tick
// labels, `max` at the top down to `min` at the bottom, at the same five positions as the lines of
// `ChartGrid`. `min` and `max` are floats (integer literals still work: they widen to float), so a
// metric whose range lives below 1, like a fitness score over 0.25..0.75, labels its axis instead
// of truncating to integers. Parts: `tchart-axis-y` and `tchart-tick` from `chart.css`.
//
// Label rule (deterministic, issue #1706): the smallest decimal count (0..6) that makes a quarter
// step whole -- the exact rule of the C++ `chart_tick_decimals`, evaluated on the step -- picks
// the precision, and every tick is printed with `toFixed` at that count, so an axis has one
// uniform precision: 0.25..0.75 labels 0.750, 0.625, 0.500, 0.375, 0.250 (step 0.125 needs three
// places), 0..1 labels 1.00, 0.75, 0.50, 0.25, 0.00, and 0..100 labels 100, 75, 50, 25, 0 (an
// integer step needs none, so integers stay clean). `toFixed` is used instead of printing the
// float directly because generated code prints a float with the shortest `std::to_chars`
// spelling, which would leak binary noise (the midpoint of 0.1..0.9 prints 0.30000000000000004)
// and switch large magnitudes to exponent form ("1e+05").
//
// Accessibility: the values are in the chart's own accessible name and in each data point, so the
// axis is a hidden `presentation` box.

export type ChartAxisYProps = { min?: double; max?: double };

export function ChartAxisY({ min = 0, max = 100 }: ChartAxisYProps) {
  const span: double = max - min;
  const step: double = abs(span) / 4;
  // Whole at 10^d? The step scaled by a power of ten must land within 1e-6 of a whole number
  // (relative to its size) -- the `chart_tick_decimals` tolerance. Inline per power: a local
  // arrow helper is a handler to the subset's rules, not a formatter.
  const decimals: int = abs(step - round(step)) <= 0.000001 * (step >= 1 ? step : 1) ? 0 : abs(
    step * 10 - round(step * 10)
  ) <= 0.000001 * (step * 10 >= 1 ? step * 10 : 1) ? 1 : abs(
    step * 100 - round(step * 100)
  ) <= 0.000001 * (step * 100 >= 1 ? step * 100 : 1) ? 2 : abs(
    step * 1000 - round(step * 1000)
  ) <= 0.000001 * (step * 1000 >= 1 ? step * 1000 : 1) ? 3 : abs(
    step * 10000 - round(step * 10000)
  ) <= 0.000001 * (step * 10000 >= 1 ? step * 10000 : 1) ? 4 : abs(
    step * 100000 - round(step * 100000)
  ) <= 0.000001 * (step * 100000 >= 1 ? step * 100000 : 1) ? 5 : 6;
  return (
    <View role="presentation" aria-hidden={true} className="tchart-axis-y">
      <Text className="tchart-tick">{max.toFixed(decimals)}</Text>
      <Text className="tchart-tick">{(min + (span * 3) / 4).toFixed(decimals)}</Text>
      <Text className="tchart-tick">{(min + span / 2).toFixed(decimals)}</Text>
      <Text className="tchart-tick">{(min + span / 4).toFixed(decimals)}</Text>
      <Text className="tchart-tick">{min.toFixed(decimals)}</Text>
    </View>
  );
}

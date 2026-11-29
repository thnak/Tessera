// SPDX-License-Identifier: MIT

// `DonutChart`, a pie with a hole (issue #1076). The same surface box as `PieChart`; the hole is
// the `inner_ratio` of the surface's `PieChartConfig` (`ChartSurface::make_pie`), so the two
// components differ only in the style hook and the C++ config. See `PieChart` for the contract.
// Parts: `tdonutchart`, `tpie-surface` from `chart.css`.

export type DonutChartProps = { label: string; id: string };

export function DonutChart({ label, id }: DonutChartProps) {
  return (
    <View role="group" aria-label={label} className="tdonutchart">
      <View id={id} role="img" aria-label={label} className="tpie-surface"></View>
    </View>
  );
}

// SPDX-License-Identifier: MIT

// The options-object chart gallery page: three `Chart` surface boxes (a bar chart with a negative,
// a stacked bar chart, a scatter chart) that developer C++ fills through `ChartSurface::make_options`
// and `ChartSurfaceHost::attach_by_id`. The type, series and options of each are a C++ `ChartSpec`;
// the page only reserves the boxes and names them. Pixels are covered by the
// `chart_options_golden` lavapipe goldens (tests/golden/baseline/chart_options/).

import { Chart } from "./Chart";

export function ChartOptionsPage() {
  return (
    <View className="g-page">
      <Text className="g-title">Chart: bar, stacked bar and scatter (options-object surfaces)</Text>
      <Chart label="Revenue and cost by quarter" id="opt-bar" />
      <Chart label="Stacked revenue by quarter" id="opt-stacked" />
      <Chart label="Latency against load" id="opt-scatter" />
    </View>
  );
}

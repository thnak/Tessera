// SPDX-License-Identifier: MIT

// The chart parts gallery page (issue #1076): a BarChart with the shared value axis, grid, category
// axis and legend, in the four theme series colors. The host switches theme, density and direction;
// the page holds no appearance logic.

import { BarChart, Bar } from "./BarChart";
import { DonutChart } from "./DonutChart";
import { PieChart } from "./PieChart";
import { AreaChart } from "./AreaChart";
import { ChartAxisX } from "./ChartAxisX";
import { ChartLegend, LegendItem } from "./ChartLegend";
import { LineChart } from "./LineChart";
import { Sparkline } from "./Sparkline";

export function ChartsPage() {
  return (
    <View className="g-page">
      <Text className="g-title">BarChart, ChartAxisY, ChartGrid, ChartLegend</Text>
      <BarChart label="Requests per region" max={80}>
        <Bar label="EU" value={64} max={80} series={1} />
        <Bar label="US" value={80} max={80} series={2} />
        <Bar label="APAC" value={36} max={80} series={3} />
        <Bar label="LATAM" value={12} max={80} series={4} />
        <Bar label="MEA" value={0} max={80} series={1} />
      </BarChart>
      <ChartAxisX start="Q1" mid="Q2" end="Q3" />
      <ChartLegend>
        <LegendItem label="Healthy" series={1} />
        <LegendItem label="Peak" series={2} />
        <LegendItem label="Degraded" series={3} />
        <LegendItem label="Down" series={4} />
      </ChartLegend>
      <Text className="g-title">
        LineChart, AreaChart and Sparkline (surfaces, filled by ChartSurfaceHost)
      </Text>
      <LineChart label="CPU load" id="cpu-chart" min={0} max={100} />
      <AreaChart label="Memory use" id="mem-chart" min={0} max={100} />
      <Sparkline label="Requests trend" id="requests-spark" />
      <Text className="g-title">
        PieChart and DonutChart (surfaces, filled by ChartSurfaceHost)
      </Text>
      <PieChart label="Traffic share" id="share-pie" />
      <DonutChart label="Storage share" id="share-donut" />
    </View>
  );
}

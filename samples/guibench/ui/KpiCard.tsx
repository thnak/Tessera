// SPDX-License-Identifier: MIT
//
// One metric card: label, value, delta pill and a sparkline of twelve bars. A component because the
// sparkline is a list prop (a record cannot carry a nested list).

import { SparkBar } from "./types";
import { SparkTick } from "./SparkTick";

export type KpiCardProps = {
  label: string;
  value: string;
  delta: string;
  tone: string;
  spark: SparkBar[];
};

export function KpiCard({ label, value, delta, tone, spark }: KpiCardProps) {
  return (
    <View className="card kpi">
      <Text className="kpi-label">{label}</Text>
      <Text className="kpi-value">{value}</Text>
      <View className={`kpi-delta ${tone}`}>
        <Text className="kpi-delta-text">{delta}</Text>
      </View>
      <View className="spark">
        {spark.map((b) => (
          <SparkTick key={b.id} h={b.h} />
        ))}
      </View>
    </View>
  );
}

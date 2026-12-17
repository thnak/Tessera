// SPDX-License-Identifier: MIT
//
// One bar of a metric card's sparkline (a component for the per-item height, see ChartSlot).

export type SparkTickProps = { h: double };

export function SparkTick({ h }: SparkTickProps) {
  return <View className="spark-bar" style={{ height: h }}></View>;
}

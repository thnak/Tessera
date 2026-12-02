// SPDX-License-Identifier: MIT
//
// One slot of the revenue chart: the bar of the shown series, or with compare on the previous period and
// the current one side by side. A component because a bar height is per-item data (#1240).

export type ChartSlotProps = { h: float; p: float; compare: bool };

export function ChartSlot({ h, p, compare }: ChartSlotProps) {
  return (
    <View className="slot">
      {!compare && <View className="bar" style={{ height: h }}></View>}
      {compare && <View className="bar-prev" style={{ height: p }}></View>}
      {compare && <View className="bar-cur" style={{ height: h }}></View>}
    </View>
  );
}

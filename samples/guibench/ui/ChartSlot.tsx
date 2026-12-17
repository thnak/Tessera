// SPDX-License-Identifier: MIT
//
// One slot of the revenue chart: the bar of the shown series, or with compare on the previous period and
// the current one side by side. A component because a bar height is per-item data (#1240). All three
// bars are always in the tree and the slot's class picks the layout (the previous bar is hidden and the current one widens to the single bar): adding or removing a node
// re-styles and re-lays-out the whole scene (see IDIOMS.md, "Show and hide without changing the tree").

export type ChartSlotProps = { h: double; p: double; compare: bool };

export function ChartSlot({ h, p, compare }: ChartSlotProps) {
  return (
    <View className={`slot ${compare ? "slot-compare" : "slot-single"}`}>
      <View className="bar-prev" style={{ height: p }}></View>
      <View className="bar-cur" style={{ height: h }}></View>
    </View>
  );
}

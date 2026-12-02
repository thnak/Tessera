// SPDX-License-Identifier: MIT
//
// One segment of the chart control (a component for the dynamic class, see NavRow).

export type SegmentButtonProps = { label: string; active: bool; onPick: () => void };

export function SegmentButton({ label, active, onPick }: SegmentButtonProps) {
  return (
    <View
      className={`segment ${active ? "segment-on" : "segment-off"}`}
      role="tab"
      aria-label={label}
      onClick={() => onPick()}
    >
      <Text className="segment-text">{label}</Text>
    </View>
  );
}

// SPDX-License-Identifier: MIT

// `SegmentedControl`, the tier-3 one-of-many switch (ADR-064 item 3,
// docs/specs/components/SegmentedControl.md): a row of segments where exactly one is chosen — a
// view mode, a unit, a filter. It is `RadioOptions` with a segmented look and the toolbar
// interaction, controlled by the caller (the selection is a scalar `int`, 1-based, like
// `RadioOptions` and `Range`).
//
// Accessibility: a `radiogroup` named by `label` with one focusable `radio` per segment, each
// reporting `aria-checked` and `aria-disabled`. The group is a `focusGroup="horizontal"`: one Tab
// stop, Left/Right rove and select (selection follows focus).

export type SegmentedControlProps = {
  label: string;
  options?: string[];
  // The chosen segment, 1-based; 0 is none.
  value?: int;
  disabled?: boolean;
  onChange?: (index: int) => void;
};

export function SegmentedControl({
  label,
  options = [],
  value = 1,
  disabled = false,
  onChange,
}: SegmentedControlProps) {
  return (
    <View role="radiogroup" aria-label={label} focusGroup="horizontal" className="tseg">
      {options.map((option, i) => (
        <View
          key={i}
          role="radio"
          tabIndex={0}
          aria-label={option}
          aria-checked={i + 1 === value}
          aria-disabled={disabled}
          className={`tseg-seg ${i + 1 === value ? "tseg-on" : "tseg-off"} ${disabled ? "tseg-disabled" : "tseg-enabled"}`}
          onClick={() => !disabled && onChange(i + 1)}
        >
          <Text className="tseg-label">{option}</Text>
        </View>
      ))}
    </View>
  );
}

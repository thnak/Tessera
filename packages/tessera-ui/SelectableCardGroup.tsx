// SPDX-License-Identifier: MIT

// `SelectableCardGroup`, a one-of-many choice drawn as cards (docs/specs/components/SelectableCardGroup.md,
// catalogue form-controls.md): pricing tiers, shipping methods. It is `SegmentedControl` with a card
// look: controlled by the caller through a 1-based `int` `value` (0 is none), options are strings
// because V1 slots cannot be indexed per row. Parts: `tscg`, `tscg-card`, `tscg-on`, `tscg-label`,
// from `card-action.css`.
//
// Accessibility: a `radiogroup` named by `label` with one focusable `radio` per card reporting
// `aria-checked` and `aria-disabled`. The group is a `focusGroup="horizontal"`: one Tab stop,
// Left/Right rove and select.

export type SelectableCardGroupProps = {
  label: string;
  options?: string[];
  // The chosen card, 1-based; 0 is none.
  value?: int;
  disabled?: boolean;
  onChange?: (index: int) => void;
};

export function SelectableCardGroup({
  label,
  options = [],
  value = 0,
  disabled = false,
  onChange,
}: SelectableCardGroupProps) {
  return (
    <View role="radiogroup" aria-label={label} focusGroup="horizontal" className="tscg">
      {options.map((option, i) => (
        <View
          key={i}
          role="radio"
          tabIndex={0}
          aria-label={option}
          aria-checked={i + 1 === value}
          aria-disabled={disabled}
          className={`tscg-card ${i + 1 === value ? "tscg-on" : "tscg-off"} ${disabled ? "tscg-disabled" : "tscg-enabled"}`}
          onClick={() => !disabled && onChange(i + 1)}
        >
          <Text className="tscg-label">{option}</Text>
        </View>
      ))}
    </View>
  );
}

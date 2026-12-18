// SPDX-License-Identifier: MIT

// `MultiSelectorOption`, one row of the listbox of a `MultiSelector` (MultiSelector.tsx,
// docs/specs/components/MultiSelector.md). Presentational like `SelectOption`: `selected` and `disabled`
// are the owner's values and an activation (click, Enter or Space, which the engine turns into a click
// for an `option`) calls `onToggle` once; a disabled option never calls it. The row adds a checkbox
// indicator box that fills with the accent when selected, so the state is never colour alone (the
// `aria-selected` state and the filled box with the on-accent edge both carry it).
// Parts: `tms-opt`, `tms-box`, `tms-opt-label`, from `multiselector.css`.

export type MultiSelectorOptionProps = {
  label: string;
  selected?: boolean;
  disabled?: boolean;
  hidden?: boolean;
  onToggle?: () => void;
};

export function MultiSelectorOption({
  label,
  selected = false,
  disabled = false,
  hidden = false,
  onToggle,
}: MultiSelectorOptionProps) {
  return (
    <View
      role="option"
      tabIndex={0}
      aria-label={label}
      aria-selected={selected}
      aria-disabled={disabled}
      className={`tms-opt ${selected ? "tms-opt-on" : "tms-opt-off"} ${disabled ? "tms-opt-disabled" : "tms-opt-enabled"} ${hidden ? "tms-opt-hidden" : ""}`}
      onClick={() => !disabled && onToggle && onToggle()}
    >
      <View aria-hidden={true} className={`tms-box ${selected ? "tms-box-on" : "tms-box-off"}`} />
      <Text className="tms-opt-label">{label}</Text>
    </View>
  );
}

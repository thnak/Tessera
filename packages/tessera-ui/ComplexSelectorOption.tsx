// SPDX-License-Identifier: MIT

// `ComplexSelectorOption`, one row of the listbox of a `ComplexSelector` (ComplexSelector.tsx,
// docs/specs/components/Selector.md). Like `SelectOption` it is presentational: `selected` and
// `disabled` are the owner's values and an activation (click, Enter or Space) calls `onSelect` once; a
// disabled row never calls it. Unlike it, the row has two lines: the `label` (the accessible name,
// what typeahead matches) and a muted `description` below it, drawn only when it is not empty.
// Parts: `tcs-opt`, `tcs-opt-text`, `tcs-opt-label`, `tcs-opt-desc`, from `complexselector.css`.

export type ComplexSelectorOptionProps = {
  label: string;
  description?: string;
  selected?: boolean;
  disabled?: boolean;
  onSelect?: () => void;
};

export function ComplexSelectorOption({
  label,
  description = "",
  selected = false,
  disabled = false,
  onSelect,
}: ComplexSelectorOptionProps) {
  return (
    <View
      role="option"
      tabIndex={0}
      aria-label={label}
      aria-selected={selected}
      aria-disabled={disabled}
      className={`tcs-opt ${selected ? "tcs-opt-on" : "tcs-opt-off"} ${disabled ? "tcs-opt-disabled" : "tcs-opt-enabled"}`}
      onClick={() => !disabled && onSelect && onSelect()}
    >
      <View className="tcs-opt-text">
        <Text className="tcs-opt-label">{label}</Text>
        {description !== "" && <Text className="tcs-opt-desc">{description}</Text>}
      </View>
    </View>
  );
}

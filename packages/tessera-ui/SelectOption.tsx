// SPDX-License-Identifier: MIT

// `SelectOption`, one row of the listbox of a `Select` or `ComboBox` (Select.tsx, ComboBox.tsx,
// docs/specs/components/Select.md). Presentational: `selected` and `disabled` are the owner's values
// and an activation (click, Enter or Space) calls `onSelect` once; a disabled option never calls it.
// Parts: `tsel-opt`, `tsel-opt-label`, from `select.css`. The chosen row is marked by the accent
// leading edge and a raised surface, never by color alone.
//
// Accessibility: a focusable `option` named by `label` (what typeahead matches) with `aria-selected`
// and `aria-disabled`; a disabled option is skipped by the arrow keys. `hidden` (ComboBox's
// filter, ADR-098) adds `tsel-opt-hidden`, which is `display: none`. `option` is not in
// `ClickSynthesizer::keyboard_activatable`, so the row's own `onKeyDown` handles Enter and Space.

import { KeyEvent } from "tessera";

export type SelectOptionProps = {
  label: string;
  selected?: boolean;
  disabled?: boolean;
  hidden?: boolean;
  onSelect?: () => void;
};

export function SelectOption({
  label,
  selected = false,
  disabled = false,
  hidden = false,
  onSelect,
}: SelectOptionProps) {
  return (
    <View
      role="option"
      tabIndex={0}
      aria-label={label}
      aria-selected={selected}
      aria-disabled={disabled}
      className={`tsel-opt ${selected ? "tsel-opt-on" : "tsel-opt-off"} ${disabled ? "tsel-opt-disabled" : "tsel-opt-enabled"} ${hidden ? "tsel-opt-hidden" : "tsel-opt-shown"}`}
      onClick={() => !disabled && onSelect && onSelect()}
      onKeyDown={(e: KeyEvent) =>
        (e.key === "Enter" || e.key === " ") && !disabled && onSelect && onSelect()}
    >
      <Text className="tsel-opt-label">{label}</Text>
    </View>
  );
}

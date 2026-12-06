// SPDX-License-Identifier: MIT

// `SearchInput`, the tier-3 search box (ADR-064 item 3, docs/specs/components/SearchInput.md):
// `TextField` with `inputMode="search"` and the `search` role's clear affordance contract. It is a
// text field whose keyboard is a search one and whose name says "search"; the clear button is the
// caller's (a `ToggleButton` or `IconButton`), so the component never owns a second tab stop.
//
// It keeps the value in its own state and reports each committed edit through `onChange`, the same
// shape TextField uses. Parts: `ttf`, `ttf-label`, `ttf-input`, `ttf-help` and `ttf-error` from
// `textfield.css`, plus the component's `tsrch` class.
//
// Accessibility: one `textbox` with `inputMode="search"`, named by `label`; a search landmark is the
// caller's (`role="search"` on its container), not the field's.

import { TextChangeEvent, useState } from "tessera";

export type SearchInputProps = {
  label: string;
  defaultValue?: string;
  placeholder?: string;
  helper?: string;
  required?: boolean;
  disabled?: boolean;
  onChange?: () => void;
};

export function SearchInput({
  label,
  defaultValue = "",
  placeholder = "",
  helper = "",
  required = false,
  disabled = false,
  onChange,
}: SearchInputProps) {
  const [value, setValue] = useState<string>(defaultValue);
  return (
    <View className={`ttf tsrch ${disabled ? "ttf-disabled" : "ttf-enabled"}`}>
      <Text part="field-label" className="ttf-label">{label}</Text>
      <TextInput
        className="ttf-input"
        aria-label={label}
        aria-required={required}
        inputMode="search"
        value={value}
        placeholder={placeholder}
        disabled={disabled}
        aria-disabled={disabled}
        onChange={(e: TextChangeEvent) => {
          setValue(e.value);
          onChange();
        }}
      />
      {helper !== "" && <Text part="field-status" className="ttf-help">{helper}</Text>}
    </View>
  );
}

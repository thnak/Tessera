// SPDX-License-Identifier: MIT

// `PasswordInput`, the tier-3 secret text field (ADR-064 item 3,
// docs/specs/components/PasswordInput.md): `TextField` with the `secure` flag on the intrinsic, the
// schema's password contract. The flag reaches the IR; the engine's redaction and the platform
// password keyboard are a runtime slice that has not landed (section 9 of the spec says so), so
// today this is the field *declared* secret rather than one redacted on screen.
//
// It is a component of its own rather than a `TextField` prop because a secret has a different
// contract: no helper that could echo the value, no `autofill` echo, and a "show" affordance that is
// the caller's own ToggleButton (the component does not add one, so a leak cannot be accidental).
// It keeps the value in its own state and reports each committed edit through `onChange`, the same
// controlled/uncontrolled shape TextField uses. Parts: `ttf`, `ttf-label`, `ttf-input`, `ttf-help`
// and `ttf-error` from `textfield.css`, plus the component's `tpw` class.
//
// Accessibility: one `textbox` with `secure`, named by `label`, with `aria-required`. The intent is
// a password field whose value is never spoken; the security bit's runtime half is the pending
// slice, so the component states the intent honestly rather than claiming it is enforced.

import { TextChangeEvent, useState } from "tessera";

export type PasswordInputProps = {
  label: string;
  defaultValue?: string;
  placeholder?: string;
  helper?: string;
  error?: string;
  required?: boolean;
  disabled?: boolean;
  onChange?: () => void;
};

export function PasswordInput({
  label,
  defaultValue = "",
  placeholder = "",
  helper = "",
  error = "",
  required = false,
  disabled = false,
  onChange,
}: PasswordInputProps) {
  const [value, setValue] = useState<string>(defaultValue);
  return (
    <View className={`ttf tpw ${error !== "" ? "ttf-invalid" : "ttf-valid"} ${disabled ? "ttf-disabled" : "ttf-enabled"}`}>
      <Text part="field-label" className="ttf-label">{label}</Text>
      <TextInput
        className="ttf-input"
        aria-label={label}
        aria-required={required}
        secure={true}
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
      {error !== "" && <Text part="field-status" className="ttf-error">{error}</Text>}
    </View>
  );
}

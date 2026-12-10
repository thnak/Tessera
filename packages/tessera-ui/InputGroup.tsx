// SPDX-License-Identifier: MIT

// `InputGroup`, the text field with fixed addons of the Instrument library (docs/specs/components/
// InputGroup.md, ADR-064 tier 3): a label, then one bordered frame holding an optional prefix addon
// ("https://", "$"), the text input and an optional suffix addon (".com", "kg"), then helper or error
// text. It is `TextField` with the addons drawn inside the frame so the unit is never part of the
// edited text. The addons are plain text (`prefixText`, `suffixText`); an icon or a button addon is a
// follow-up (the spec, section 9).
//
// The value lives in the component and each committed edit calls the payload-free `onChange` (a
// string is not a scalar callback payload in V1, component-model-v1.md section 3; a caller that needs
// the text binds a `bind::` member). Parts: `tigr`, `tigr-label`, `tigr-frame`, `tigr-addon`,
// `tigr-input`, `tigr-help` and `tigr-error` from `input-group.css`; the label carries the shared
// `field-label` part and the help and error texts `field-status`. State classes: `tigr-invalid`,
// `tigr-disabled`.
//
// Accessibility: one `textbox` named by `label` with `aria-required`; the addons are `aria-hidden`
// because they are part of the visible label and layout, not separate controls. A disabled group
// takes no focus. A non-empty `error` is rendered as text (color is never the only signal).

import { TextChangeEvent, useState } from "tessera";

export type InputGroupProps = {
  label: string;
  prefixText?: string;
  suffixText?: string;
  defaultValue?: string;
  placeholder?: string;
  helper?: string;
  error?: string;
  required?: boolean;
  disabled?: boolean;
  readOnly?: boolean;
  onChange?: () => void;
  onSubmit?: () => void;
};

export function InputGroup({
  label,
  prefixText = "",
  suffixText = "",
  defaultValue = "",
  placeholder = "",
  helper = "",
  error = "",
  required = false,
  disabled = false,
  readOnly = false,
  onChange,
  onSubmit,
}: InputGroupProps) {
  const [value, setValue] = useState<string>(defaultValue);
  return (
    <View className={`tigr ${error !== "" ? "tigr-invalid" : "tigr-valid"} ${disabled ? "tigr-disabled" : "tigr-enabled"}`}>
      <Text part="field-label" className="tigr-label">{label}</Text>
      <View className="tigr-frame">
        {prefixText !== "" && (
          <View aria-hidden={true} className="tigr-addon tigr-addon-start">
            <Text>{prefixText}</Text>
          </View>
        )}
        <TextInput
          className="tigr-input"
          aria-label={label}
          aria-required={required}
          value={value}
          placeholder={placeholder}
          disabled={disabled}
          readOnly={readOnly}
          aria-disabled={disabled}
          onChange={(e: TextChangeEvent) => {
            setValue(e.value);
            onChange();
          }}
          onSubmit={onSubmit}
        />
        {suffixText !== "" && (
          <View aria-hidden={true} className="tigr-addon tigr-addon-end">
            <Text>{suffixText}</Text>
          </View>
        )}
      </View>
      {helper !== "" && <Text part="field-status" className="tigr-help">{helper}</Text>}
      {error !== "" && <Text part="field-status" className="tigr-error">{error}</Text>}
    </View>
  );
}

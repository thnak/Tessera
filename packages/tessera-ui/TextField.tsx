// SPDX-License-Identifier: MIT

// `TextField`, the single-line text input of the Instrument library (issue #240, stage 1, ADR-047).
// It is the `TextInput` intrinsic with the label, helper and error text a settings screen needs:
// the intrinsic names are reserved by the schema, so the component is `TextField`. It keeps the
// value in its own state (starting at `defaultValue`) and reports each committed edit through the
// payload-free `onChange`; a string is not a scalar callback payload in V1 (component-model-v1.md
// section 3), so a caller that needs the text binds a `bind::` member.
// A text field has one free event slot (the runtime takes six of a node's eight and the change
// handler one), so focus, blur and submit are not forwarded; the focus ring is the stylesheet's
// `:focus-visible`.
//
// Why it does not compose `Field`: `Field` requires an `onValidate` payload callback that only a
// surrounding `Form` can satisfy, so the same label, helper and error structure is restated here
// (#1064, #1091). Parts: `ttf`, `ttf-label`, `ttf-input`, `ttf-help` and `ttf-error`, from
// `textfield.css`; the label also carries the shared `field-label` part and the help/error texts
// `field-status`, so a theme styles them once across every field component. The state classes are
// `ttf-invalid` and `ttf-disabled`.
//
// Accessibility: one `textbox` named by `label`, with `aria-required`. A disabled field takes no
// focus and no input (`disabled` and `aria-disabled`, which makes the runtime skip it). A non-empty
// `error` shows the message below the field in the danger color; the color is never the only signal
// because the message text itself is rendered. `readOnly` (issue #1090) is the editor's read-only
// flag: the field takes focus and can be selected and copied, but no edit is committed.

import { TextChangeEvent, useState } from "tessera";

export type TextFieldProps = {
  label: string;
  defaultValue?: string;
  placeholder?: string;
  helper?: string;
  error?: string;
  required?: boolean;
  disabled?: boolean;
  readOnly?: boolean;
  onChange?: () => void;
};

export function TextField({
  label,
  defaultValue = "",
  placeholder = "",
  helper = "",
  error = "",
  required = false,
  disabled = false,
  readOnly = false,
  onChange,
}: TextFieldProps) {
  const [value, setValue] = useState<string>(defaultValue);
  return (
    <View className={`ttf ${error !== "" ? "ttf-invalid" : "ttf-valid"} ${disabled ? "ttf-disabled" : "ttf-enabled"} ${readOnly ? "ttf-readonly" : "ttf-editable"}`}>
      <Text part="field-label" className="ttf-label">{label}</Text>
      <TextInput
        className="ttf-input"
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
      />
      {helper !== "" && <Text part="field-status" className="ttf-help">{helper}</Text>}
      {error !== "" && <Text part="field-status" className="ttf-error">{error}</Text>}
    </View>
  );
}

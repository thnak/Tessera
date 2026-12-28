// SPDX-License-Identifier: MIT

// `TextField`, the single-line text input of the Instrument library (issue #240, stage 1, ADR-047).
// It is the `TextInput` intrinsic with the label, helper and error text a settings screen needs:
// the intrinsic names are reserved by the schema, so the component is `TextField`. It keeps the
// value in its own state (starting at `defaultValue`) and reports each committed edit through
// `onChange(value)` with the new text (#1091); a caller that does not need it may pass a handler that
// takes no argument. With
// `controlled` the field shows `value` instead: an edit the caller does not put there is undone.
// `onSubmit` (Enter, issue #1246) is forwarded as the payload-free callback the component takes;
// the field is single-line, so Enter submits rather than inserting a line break. `onFocus` and
// `onBlur` are forwarded on the root box (issue #1083): `Focus`/`Blur` bindings bubble from the
// input, which keeps its one free event slot for `onSubmit`.
//
// Why it does not compose `Field`: `Field` requires an `onValidate` payload callback that only a
// surrounding `Form` can satisfy (#1064, #1091). It composes the parts `Field` is made of instead:
// `FieldLabel` and `FieldStatus` (issue #1386), multi-root components (ADR-133) whose lines land
// directly in this container, so the tree is the one these fields always had. Parts: `ttf`,
// `ttf-label`, `ttf-input`, `ttf-help` and `ttf-error`, from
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
import { FieldLabel } from "./FieldLabel";
import { FieldStatus } from "./FieldStatus";

export type TextFieldProps = {
  label: string;
  defaultValue?: string;
  value?: string;
  controlled?: boolean;
  placeholder?: string;
  helper?: string;
  error?: string;
  required?: boolean;
  disabled?: boolean;
  readOnly?: boolean;
  onChange?: (value: string) => void;
  onSubmit?: () => void;
  onFocus?: () => void;
  onBlur?: () => void;
};

export function TextField({
  label,
  defaultValue = "",
  value = "",
  controlled = false,
  placeholder = "",
  helper = "",
  error = "",
  required = false,
  disabled = false,
  readOnly = false,
  onChange,
  onSubmit,
  onFocus,
  onBlur,
}: TextFieldProps) {
  const [own, setOwn] = useState<string>(defaultValue);
  return (
    <View
      className={`ttf ${error !== "" ? "ttf-invalid" : "ttf-valid"} ${disabled ? "ttf-disabled" : "ttf-enabled"} ${readOnly ? "ttf-readonly" : "ttf-editable"}`}
      onFocus={() => onFocus && onFocus()}
      onBlur={() => onBlur && onBlur()}
    >
      <FieldLabel label={label} className="ttf-label" />
      <TextInput
        className="ttf-input"
        aria-label={label}
        aria-required={required}
        value={controlled ? value : own}
        placeholder={placeholder}
        disabled={disabled}
        readOnly={readOnly}
        aria-disabled={disabled}
        onChange={(e: TextChangeEvent) => {
          setOwn(e.value);
          onChange(e.value);
        }}
        onSubmit={onSubmit}
      />
      <FieldStatus
        help={helper}
        error={error}
        helpClass="ttf-help"
        errorClass="ttf-error"
        hideEmpty
      />
    </View>
  );
}

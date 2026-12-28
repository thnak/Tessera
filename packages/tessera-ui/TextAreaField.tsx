// SPDX-License-Identifier: MIT

// `TextAreaField`, the multi-line text input of the Instrument library (issue #240, stage 1, ADR-047).
// It is the `TextArea` intrinsic with the label, helper and error text a settings screen needs:
// the intrinsic names are reserved by the schema, so the component is `TextAreaField`. It keeps the
// value in its own state (starting at `defaultValue`) and reports each committed edit through
// `onChange(value)` with the new text (#1091); a caller that does not need it may pass a handler that
// takes no argument. With
// `controlled` the field shows `value` instead: an edit the caller does not put there is undone. `rows` is the number of visible
// lines; Enter inserts a line break, so there is no `onSubmit`.
//
// Why it does not compose `Field`: `Field` requires an `onValidate` payload callback that only a
// surrounding `Form` can satisfy (#1064, #1091). It composes the parts `Field` is made of instead:
// `FieldLabel` and `FieldStatus` (issue #1386), multi-root components (ADR-133) whose lines land
// directly in this container, so the tree is the one these fields always had. Parts: `ttf`,
// `ttf-label`, `ttf-area`, `ttf-help` and `ttf-error`, from
// `textfield.css` (shared with `TextField`); the label also carries the shared `field-label` part
// and the help/error texts `field-status`. The state classes are `ttf-invalid` and `ttf-disabled`.
// `onFocus` and `onBlur` are forwarded on the root box (issue #1083): `Focus`/`Blur` bindings
// bubble from the area, so its event slots stay free for the editor and `onChange`.
//
// Accessibility: one `textbox` named by `label`, with `aria-required`. A disabled field takes no
// focus and no input (`disabled` and `aria-disabled`, which makes the runtime skip it). A non-empty
// `error` shows the message below the field in the danger color; the color is never the only signal
// because the message text itself is rendered. `readOnly` (issue #1090) is the editor's read-only
// flag: the field takes focus and can be selected and copied, but no edit is committed.

import { TextChangeEvent, useState } from "tessera";
import { FieldLabel } from "./FieldLabel";
import { FieldStatus } from "./FieldStatus";

export type TextAreaFieldProps = {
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
  onFocus?: () => void;
  onBlur?: () => void;
  rows?: int;
};

export function TextAreaField({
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
  onFocus,
  onBlur,
  rows = 3,
}: TextAreaFieldProps) {
  const [own, setOwn] = useState<string>(defaultValue);
  return (
    <View
      className={`ttf ${error !== "" ? "ttf-invalid" : "ttf-valid"} ${disabled ? "ttf-disabled" : "ttf-enabled"} ${readOnly ? "ttf-readonly" : "ttf-editable"}`}
      onFocus={() => onFocus && onFocus()}
      onBlur={() => onBlur && onBlur()}
    >
      <FieldLabel label={label} className="ttf-label" />
      <TextArea
        className="ttf-area"
        rows={rows}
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

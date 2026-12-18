// SPDX-License-Identifier: MIT

// A labelled single-line text input. Parts: `tfield` (root), `tfield-label` (a micro label),
// `tfield-control` (the recessed slot), `tfield-note` (`tfield-error` when invalid, with an LED).
// The error replaces the hint and is announced through aria-describedby; `aria-invalid` drives the
// danger edge.
// Port note: the `onChange` callback carries Tessera's `TextChangeEvent` payload record (a string
// scalar callback is not an IR form yet, #1091), forwarded straight to the native input. The label is
// a View `div` so its text run and the conditional required marker can coexist.
import { useId, type TextChangeEvent } from "react";
import "./field.css";

export type TextFieldProps = {
  label: string;
  value: string;
  onChange?: (event: TextChangeEvent) => void;
  hint?: string;
  error?: string;
  placeholder?: string;
  disabled?: boolean;
  required?: boolean;
  mono?: boolean;
  forceFocus?: boolean;
};

export function TextField({
  label,
  value,
  onChange,
  hint = "",
  error = "",
  placeholder = "",
  disabled = false,
  required = false,
  mono = false,
  forceFocus = false,
}: TextFieldProps) {
  const id = useId();
  const noteId = `${id}-note`;
  const note = error || hint;
  return (
    <div className={`tfield ${disabled ? "tfield-disabled" : ""}`}>
      <div className="tfield-label m-micro">
        {label}
        {required ? <span className="tfield-required"> (required)</span> : null}
      </div>
      <input
        id={id}
        className={`tfield-control ${mono ? "mono" : ""} ${forceFocus ? "is-focus" : ""}`}
        value={value}
        placeholder={placeholder}
        disabled={disabled}
        aria-invalid={error !== "" ? true : false}
        aria-describedby={noteId}
        onChange={onChange}
      />
      {note !== "" ? (
        <div id={noteId} className={`tfield-note ${error !== "" ? "tfield-error" : ""}`}>
          {error !== "" ? <span className="m-led m-led-warn" aria-hidden="true" /> : null}
          <span>{note}</span>
        </div>
      ) : null}
    </div>
  );
}

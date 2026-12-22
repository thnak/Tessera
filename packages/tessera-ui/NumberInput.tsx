// SPDX-License-Identifier: MIT

// `NumberInput`, the tier-3 numeric field of the Instrument library (ADR-064 item 3,
// docs/specs/components/NumberInput.md): a text field whose keyboard is `numeric`, plus the
// decrement and increment steps a number expects. It keeps the value in its own state (starting at
// `defaultValue`, clamped to `[min, max]`) and reports every committed change through
// `onChange(value: int)`, a scalar callback (component-model-v1.md section 3, #1069), so a caller
// that needs the value in a form binds it there.
//
// The value is edited as text: typing stores a draft, and blur (or Enter, handled on the wrapper
// because a controlled field has one free event slot, #1090) parses the whole draft with the strict
// `parseIntOr` (#803) and commits the clamped result. The step buttons clamp too, and a step at a
// bound is a no-op rather than a wrap. Parts: `tni`, `tni-label`, `tni-row`, `tni-step`,
// `tni-input`, `tni-help` and `tni-error`; the label also carries the shared `field-label` part and
// the help/error texts `field-status`, so a theme styles every field once.
//
// Accessibility: the box is a `group` named by `label`; the input is a `textbox` with
// `inputMode="numeric"` and the same name, and the two steps are `button`s named "Decrease <label>"
// and "Increase <label>" (the runtime synthesizes their keyboard click, so Space and Enter step as
// a click does). A disabled field takes no focus and no input, and its steps report
// `aria-disabled`.

import { KeyEvent, TextChangeEvent, useState } from "tessera";

export type NumberInputProps = {
  label: string;
  min?: int;
  max?: int;
  step?: int;
  defaultValue?: int;
  placeholder?: string;
  helper?: string;
  error?: string;
  required?: boolean;
  disabled?: boolean;
  onChange?: (value: int) => void;
};

export function NumberInput({
  label,
  min = 0,
  max = 100,
  step = 1,
  defaultValue = 0,
  placeholder = "",
  helper = "",
  error = "",
  required = false,
  disabled = false,
  onChange,
}: NumberInputProps) {
  const [value, setValue] = useState<int>(defaultValue);
  // The text being typed, and whether the field is showing it: outside an edit the field shows the
  // committed value, so a draft never outlives the edit that made it.
  const [editing, setEditing] = useState<boolean>(false);
  const [draft, setDraft] = useState<string>("");
  const current = clamp(value, min, max);
  const shown = editing ? draft : `${current}`;
  const atMin = current <= min;
  const atMax = current >= max;
  return (
    <View
      role="group"
      aria-label={label}
      className={`tni ${error !== "" ? "tni-invalid" : "tni-valid"} ${disabled ? "tni-disabled" : "tni-enabled"}`}
      onKeyDown={(e: KeyEvent) => {
        if (e.key === "Enter") {
          const next = clamp(parseIntOr(draft, current), min, max);
          if (next !== current) {
            onChange(next);
          }
          setValue(next);
          setEditing(false);
          setDraft("");
        }
      }}
    >
      <Text part="field-label" className="tni-label">{label}</Text>
      <View className="tni-row">
        <View
          role="button"
          tabIndex={0}
          aria-label={`Decrease ${label}`}
          aria-disabled={disabled || atMin}
          className={`tni-step ${disabled || atMin ? "tni-step-off" : "tni-step-on"}`}
          onClick={() => {
            !disabled && !atMin && onChange(current - step);
            !disabled && !atMin && setEditing(false);
            !disabled && !atMin && setValue(current - step);
          }}
        >
          <Text className="tni-step-glyph">-</Text>
        </View>
        <TextInput
          className="tni-input"
          aria-label={label}
          aria-required={required}
          inputMode="numeric"
          value={shown}
          placeholder={placeholder}
          disabled={disabled}
          aria-disabled={disabled}
          onChange={(e: TextChangeEvent) => {
            setEditing(true);
            setDraft(e.value);
          }}
          onBlur={() => {
            const next = clamp(parseIntOr(draft, current), min, max);
            if (next !== current) {
              onChange(next);
            }
            setValue(next);
            setEditing(false);
            setDraft("");
          }}
        />
        <View
          role="button"
          tabIndex={0}
          aria-label={`Increase ${label}`}
          aria-disabled={disabled || atMax}
          className={`tni-step ${disabled || atMax ? "tni-step-off" : "tni-step-on"}`}
          onClick={() => {
            !disabled && !atMax && onChange(current + step);
            !disabled && !atMax && setEditing(false);
            !disabled && !atMax && setValue(current + step);
          }}
        >
          <Text className="tni-step-glyph">+</Text>
        </View>
      </View>
      {helper !== "" && <Text part="field-status" className="tni-help">{helper}</Text>}
      {error !== "" && <Text part="field-status" className="tni-error">{error}</Text>}
    </View>
  );
}

// SPDX-License-Identifier: MIT

// `PinInput`, the one-time-code entry of the Instrument library (v1-widget-set.md section 5): a row of
// single-character cells. The subset has no loop over a count and no way to split a string, so each
// cell is its own `TextInput` (`maxLength={1}`) with its own string state, and `length` (4 to 6)
// chooses how many are drawn: cells 1 to 4 always, cells 5 and 6 only when `length` reaches them.
//
// Focus: typing a character moves focus to the next cell (`r.focus()` on a `useRef`); Backspace in
// an empty cell clears the previous one and focuses it; ArrowLeft and ArrowRight move between cells.
// The key handlers sit on each cell's wrapper View, where the input's key events bubble (the input
// has one free event slot and `onChange` uses it, as in `TextField`). `mask` makes every cell a
// secure input. `readOnly` and `disabled` apply to every cell (`disabled` is `aria-disabled`).
//
// Callbacks: `onChange` fires after every cell edit and `onComplete` when an edit leaves every cell
// of `length` filled. Both are payload-free: a string is not a scalar callback payload in V1
// (component-model-v1.md section 3), so a caller that needs the code binds a `bind::` member, as
// with `TextField`. A non-empty `error` shows the message below the row and marks the cells
// invalid (the text is the signal, not the color alone). Parts: `tpin`, `tpin-row`, `tpin-cell`,
// `tpin-input`, `tpin-error` from `pin-input.css`; state classes `tpin-invalid` and `tpin-disabled`.
//
// Accessibility: a `group` named `label`; each cell is a `textbox` named "<label> digit n".

import { KeyEvent, TextChangeEvent, useRef, useState } from "tessera";

export type PinInputProps = {
  label: string;
  length?: int;
  mask?: boolean;
  error?: string;
  readOnly?: boolean;
  disabled?: boolean;
  numeric?: boolean;
  onChange?: () => void;
  onComplete?: () => void;
};

export function PinInput({
  label,
  length = 6,
  mask = false,
  error = "",
  readOnly = false,
  disabled = false,
  numeric = false,
  onChange,
  onComplete,
}: PinInputProps) {
  const [c1, setC1] = useState<string>("");
  const [c2, setC2] = useState<string>("");
  const [c3, setC3] = useState<string>("");
  const [c4, setC4] = useState<string>("");
  const [c5, setC5] = useState<string>("");
  const [c6, setC6] = useState<string>("");
  const r1 = useRef<TextInput>(null);
  const r2 = useRef<TextInput>(null);
  const r3 = useRef<TextInput>(null);
  const r4 = useRef<TextInput>(null);
  const r5 = useRef<TextInput>(null);
  const r6 = useRef<TextInput>(null);
  return (
    <View
      role="group"
      aria-label={label}
      className={`tpin ${error !== "" ? "tpin-invalid" : "tpin-valid"} ${disabled ? "tpin-disabled" : "tpin-enabled"}`}
    >
      <View className="tpin-row">
        {(
          <View
            className="tpin-cell"
            onKeyDown={(e: KeyEvent) => {
              if (e.key === "ArrowRight") {
                r2.focus();
              }
            }}
          >
            <TextInput
              ref={r1}
              className="tpin-input"
              aria-label={`${label} digit 1`}
              maxLength={1}
              secure={mask}
              value={c1}
              disabled={disabled}
              readOnly={readOnly}
              aria-disabled={disabled}
              onChange={(e: TextChangeEvent) => {
                setC1(!numeric || "0123456789".includes(e.value) ? e.value : c1);
                if (e.value !== "") {
                  r2.focus();
                }
                onChange();
                e.value !== "" &&
                  c2 !== "" &&
                  c3 !== "" &&
                  c4 !== "" &&
                  (length < 5 || c5 !== "") &&
                  (length < 6 || c6 !== "") &&
                  onComplete();
              }}
            />
          </View>
        )}
        {(
          <View
            className="tpin-cell"
            onKeyDown={(e: KeyEvent) => {
              if (e.key === "Backspace" && c2 === "") {
                setC1("");
                r1.focus();
              }
              if (e.key === "ArrowLeft") {
                r1.focus();
              }
              if (e.key === "ArrowRight") {
                r3.focus();
              }
            }}
          >
            <TextInput
              ref={r2}
              className="tpin-input"
              aria-label={`${label} digit 2`}
              maxLength={1}
              secure={mask}
              value={c2}
              disabled={disabled}
              readOnly={readOnly}
              aria-disabled={disabled}
              onChange={(e: TextChangeEvent) => {
                setC2(!numeric || "0123456789".includes(e.value) ? e.value : c2);
                if (e.value !== "") {
                  r3.focus();
                }
                onChange();
                e.value !== "" &&
                  c1 !== "" &&
                  c3 !== "" &&
                  c4 !== "" &&
                  (length < 5 || c5 !== "") &&
                  (length < 6 || c6 !== "") &&
                  onComplete();
              }}
            />
          </View>
        )}
        {(
          <View
            className="tpin-cell"
            onKeyDown={(e: KeyEvent) => {
              if (e.key === "Backspace" && c3 === "") {
                setC2("");
                r2.focus();
              }
              if (e.key === "ArrowLeft") {
                r2.focus();
              }
              if (e.key === "ArrowRight") {
                r4.focus();
              }
            }}
          >
            <TextInput
              ref={r3}
              className="tpin-input"
              aria-label={`${label} digit 3`}
              maxLength={1}
              secure={mask}
              value={c3}
              disabled={disabled}
              readOnly={readOnly}
              aria-disabled={disabled}
              onChange={(e: TextChangeEvent) => {
                setC3(!numeric || "0123456789".includes(e.value) ? e.value : c3);
                if (e.value !== "") {
                  r4.focus();
                }
                onChange();
                e.value !== "" &&
                  c1 !== "" &&
                  c2 !== "" &&
                  c4 !== "" &&
                  (length < 5 || c5 !== "") &&
                  (length < 6 || c6 !== "") &&
                  onComplete();
              }}
            />
          </View>
        )}
        {(
          <View
            className="tpin-cell"
            onKeyDown={(e: KeyEvent) => {
              if (e.key === "Backspace" && c4 === "") {
                setC3("");
                r3.focus();
              }
              if (e.key === "ArrowLeft") {
                r3.focus();
              }
              if (e.key === "ArrowRight" && length > 4) {
                r5.focus();
              }
            }}
          >
            <TextInput
              ref={r4}
              className="tpin-input"
              aria-label={`${label} digit 4`}
              maxLength={1}
              secure={mask}
              value={c4}
              disabled={disabled}
              readOnly={readOnly}
              aria-disabled={disabled}
              onChange={(e: TextChangeEvent) => {
                setC4(!numeric || "0123456789".includes(e.value) ? e.value : c4);
                if (e.value !== "" && length > 4) {
                  r5.focus();
                }
                onChange();
                e.value !== "" &&
                  c1 !== "" &&
                  c2 !== "" &&
                  c3 !== "" &&
                  (length < 5 || c5 !== "") &&
                  (length < 6 || c6 !== "") &&
                  onComplete();
              }}
            />
          </View>
        )}
        {length >= 5 && (
          <View
            className="tpin-cell"
            onKeyDown={(e: KeyEvent) => {
              if (e.key === "Backspace" && c5 === "") {
                setC4("");
                r4.focus();
              }
              if (e.key === "ArrowLeft") {
                r4.focus();
              }
              if (e.key === "ArrowRight" && length > 5) {
                r6.focus();
              }
            }}
          >
            <TextInput
              ref={r5}
              className="tpin-input"
              aria-label={`${label} digit 5`}
              maxLength={1}
              secure={mask}
              value={c5}
              disabled={disabled}
              readOnly={readOnly}
              aria-disabled={disabled}
              onChange={(e: TextChangeEvent) => {
                setC5(!numeric || "0123456789".includes(e.value) ? e.value : c5);
                if (e.value !== "" && length > 5) {
                  r6.focus();
                }
                onChange();
                e.value !== "" &&
                  c1 !== "" &&
                  c2 !== "" &&
                  c3 !== "" &&
                  c4 !== "" &&
                  (length < 6 || c6 !== "") &&
                  onComplete();
              }}
            />
          </View>
        )}
        {length >= 6 && (
          <View
            className="tpin-cell"
            onKeyDown={(e: KeyEvent) => {
              if (e.key === "Backspace" && c6 === "") {
                setC5("");
                r5.focus();
              }
              if (e.key === "ArrowLeft") {
                r5.focus();
              }
            }}
          >
            <TextInput
              ref={r6}
              className="tpin-input"
              aria-label={`${label} digit 6`}
              maxLength={1}
              secure={mask}
              value={c6}
              disabled={disabled}
              readOnly={readOnly}
              aria-disabled={disabled}
              onChange={(e: TextChangeEvent) => {
                setC6(!numeric || "0123456789".includes(e.value) ? e.value : c6);
                onChange();
                e.value !== "" &&
                  c1 !== "" &&
                  c2 !== "" &&
                  c3 !== "" &&
                  c4 !== "" &&
                  (length < 5 || c5 !== "") &&
                  onComplete();
              }}
            />
          </View>
        )}
      </View>
      {error !== "" && <Text part="field-status" className="tpin-error">{error}</Text>}
    </View>
  );
}

// SPDX-License-Identifier: MIT

// `PinInput`, the one-time-code entry of the Instrument library (v1-widget-set.md section 5): a row of
// single-character cells. Each cell is its own `TextInput` (`maxLength={1}`) with its own string state,
// and `length` (4 to 6) chooses how many are drawn: cells 1 to 4 always, cells 5 and 6 only when
// `length` reaches them.
//
// Default value: `defaultValue` seeds the cells at construction, one byte per cell
// (`defaultValue.slice(0, 1)`, `slice(1, 2)`, ...). The string slice is byte-based (the same
// `string_slice` rule the IR evaluator uses), so an ASCII code seeds exactly; a multi-byte character
// splits into raw bytes across cells, which is the documented byte contract, not a code-point split.
// Seeding never fires `onChange` or `onComplete`.
//
// Paste: Ctrl/Cmd+V on a cell asks `useClipboardRead` for the clipboard text (the key handler on the
// cell prevents the editor's own paste first, so the whole code is not dumped into one cell), and
// the arriving text is distributed across the cells from the focused one onward. When `numeric` is
// set, only digit bytes are distributed, collected from the first six bytes of the pasted text; the
// rest are skipped. Otherwise bytes are taken as they are. Focus lands on the cell after the last
// one filled (or stays on the last drawn cell when the paste filled to the end), `onChange` fires
// once for the distribution, and `onComplete` fires once when every drawn cell is filled afterwards.
// A multi-character commit that arrives as text instead (an IME commit or a platform paste delivered
// as `EditText`) is distributed the same way from that cell. A failed clipboard read (no seam,
// unsupported backend) distributes nothing and fires no callbacks. `readOnly` and `disabled` never
// paste.
//
// Focus: typing a character moves focus to the next cell (`r.focus()` on a `useRef`); Backspace in
// an empty cell clears the previous one and focuses it; ArrowLeft and ArrowRight move between cells.
// The key handlers sit on each cell's wrapper View, where the input's key events bubble (the input
// has one free event slot and `onChange` uses it, as in `TextField`). `mask` makes every cell a
// secure input. `readOnly` and `disabled` apply to every cell (`disabled` is `aria-disabled`).
//
// Callbacks: `onChange` fires after every cell edit (once per paste distribution) and `onComplete`
// when an edit leaves every cell of `length` filled. Both are payload-free: a string is not a scalar
// callback payload in V1 (component-model-v1.md section 3), so a caller that needs the code binds a
// `bind::` member, as with `TextField`. A non-empty `error` shows the message below the row and marks
// the cells invalid (the text is the signal, not the color alone). Parts: `tpin`, `tpin-row`,
// `tpin-cell`, `tpin-input`, `tpin-error` from `pin-input.css`; state classes `tpin-invalid` and
// `tpin-disabled`.
//
// Accessibility: a `group` named `label`; each cell is a `textbox` named "<label> digit n".

import {
  KeyEvent,
  TextChangeEvent,
  useClipboardRead,
  useEffect,
  useRef,
  useState,
} from "tessera";

export type PinInputProps = {
  label: string;
  length?: int;
  mask?: boolean;
  error?: string;
  readOnly?: boolean;
  disabled?: boolean;
  numeric?: boolean;
  defaultValue?: string;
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
  defaultValue = "",
  onChange,
  onComplete,
}: PinInputProps) {
  const [c1, setC1] = useState<string>(defaultValue.slice(0, 1));
  const [c2, setC2] = useState<string>(defaultValue.slice(1, 2));
  const [c3, setC3] = useState<string>(defaultValue.slice(2, 3));
  const [c4, setC4] = useState<string>(defaultValue.slice(3, 4));
  const [c5, setC5] = useState<string>(defaultValue.slice(4, 5));
  const [c6, setC6] = useState<string>(defaultValue.slice(5, 6));
  const [pasteActive, setPasteActive] = useState<boolean>(false);
  const [pasteCell, setPasteCell] = useState<int>(1);
  const [distText, setDistText] = useState<string>("");
  const [distFrom, setDistFrom] = useState<int>(1);
  const [distDone, setDistDone] = useState<boolean>(false);
  const r1 = useRef<TextInput>(null);
  const r2 = useRef<TextInput>(null);
  const r3 = useRef<TextInput>(null);
  const r4 = useRef<TextInput>(null);
  const r5 = useRef<TextInput>(null);
  const r6 = useRef<TextInput>(null);
  const clip = useClipboardRead({ active: pasteActive });
  // Distribution: a paste request (`pasteActive`, from Ctrl/Cmd+V) or a multi-character commit
  // (`distText`, from a cell's `onChange`) writes successive bytes of the text into the cells from
  // the remembered start cell onward. The subset has no count loop, so each cell's new value is a
  // cascade on the start cell; a cell the paste does not reach keeps its value. `numeric` collects
  // digit bytes from the first six bytes of the text (the `+ ""` idiom folds one position at a
  // time; an absent byte slices to "" and contributes nothing). Focus lands after the last filled
  // cell, and `distDone` arms the callback effect below. An inline effect holds setters and focus
  // calls only, never callback props, which is why the callbacks live in their own effect.
  useEffect(() => {
    const raw: string = distText !== "" ? distText : clip.text;
    const start: int = distText !== "" ? distFrom : pasteCell;
    const d0 = "0123456789".includes(raw.slice(0, 1)) ? raw.slice(0, 1) : "";
    const d1 = "0123456789".includes(raw.slice(1, 2)) ? raw.slice(1, 2) : "";
    const d2 = "0123456789".includes(raw.slice(2, 3)) ? raw.slice(2, 3) : "";
    const d3 = "0123456789".includes(raw.slice(3, 4)) ? raw.slice(3, 4) : "";
    const d4 = "0123456789".includes(raw.slice(4, 5)) ? raw.slice(4, 5) : "";
    const d5 = "0123456789".includes(raw.slice(5, 6)) ? raw.slice(5, 6) : "";
    const f1 = d0 + d1 + d2 + d3 + d4 + d5;
    const text: string = numeric ? f1 : raw;
    const active = distText !== "" || (clip.read && pasteActive);
    const ch1 = start === 1 && text.slice(0, 1) !== "" ? text.slice(0, 1) : c1;
    const ch2 =
      start === 1
        ? text.slice(1, 2) !== ""
          ? text.slice(1, 2)
          : c2
        : start === 2
          ? text.slice(0, 1) !== ""
            ? text.slice(0, 1)
            : c2
          : c2;
    const ch3 =
      start === 1
        ? text.slice(2, 3) !== ""
          ? text.slice(2, 3)
          : c3
        : start === 2
          ? text.slice(1, 2) !== ""
            ? text.slice(1, 2)
            : c3
          : start === 3
            ? text.slice(0, 1) !== ""
              ? text.slice(0, 1)
              : c3
            : c3;
    const ch4 =
      start === 1
        ? text.slice(3, 4) !== ""
          ? text.slice(3, 4)
          : c4
        : start === 2
          ? text.slice(2, 3) !== ""
            ? text.slice(2, 3)
            : c4
          : start === 3
            ? text.slice(1, 2) !== ""
              ? text.slice(1, 2)
              : c4
            : start === 4
              ? text.slice(0, 1) !== ""
                ? text.slice(0, 1)
                : c4
              : c4;
    const ch5 =
      length >= 5
        ? start === 1
          ? text.slice(4, 5) !== ""
            ? text.slice(4, 5)
            : c5
          : start === 2
            ? text.slice(3, 4) !== ""
              ? text.slice(3, 4)
              : c5
            : start === 3
              ? text.slice(2, 3) !== ""
                ? text.slice(2, 3)
                : c5
              : start === 4
                ? text.slice(1, 2) !== ""
                  ? text.slice(1, 2)
                  : c5
                : start === 5
                  ? text.slice(0, 1) !== ""
                    ? text.slice(0, 1)
                    : c5
                  : c5
        : c5;
    const ch6 =
      length >= 6
        ? start === 1
          ? text.slice(5, 6) !== ""
            ? text.slice(5, 6)
            : c6
          : start === 2
            ? text.slice(4, 5) !== ""
              ? text.slice(4, 5)
              : c6
            : start === 3
              ? text.slice(3, 4) !== ""
                ? text.slice(3, 4)
                : c6
              : start === 4
                ? text.slice(2, 3) !== ""
                  ? text.slice(2, 3)
                  : c6
                : start === 5
                  ? text.slice(1, 2) !== ""
                    ? text.slice(1, 2)
                    : c6
                  : start === 6
                    ? text.slice(0, 1) !== ""
                      ? text.slice(0, 1)
                      : c6
                    : c6
        : c6;
    const recv1 = start === 1 && text.slice(0, 1) !== "";
    const recv2 =
      (start === 1 && text.slice(1, 2) !== "") || (start === 2 && text.slice(0, 1) !== "");
    const recv3 =
      (start === 1 && text.slice(2, 3) !== "") ||
      (start === 2 && text.slice(1, 2) !== "") ||
      (start === 3 && text.slice(0, 1) !== "");
    const recv4 =
      (start === 1 && text.slice(3, 4) !== "") ||
      (start === 2 && text.slice(2, 3) !== "") ||
      (start === 3 && text.slice(1, 2) !== "") ||
      (start === 4 && text.slice(0, 1) !== "");
    const recv5 =
      length >= 5 &&
      ((start === 1 && text.slice(4, 5) !== "") ||
        (start === 2 && text.slice(3, 4) !== "") ||
        (start === 3 && text.slice(2, 3) !== "") ||
        (start === 4 && text.slice(1, 2) !== "") ||
        (start === 5 && text.slice(0, 1) !== ""));
    const recv6 =
      length >= 6 &&
      ((start === 1 && text.slice(5, 6) !== "") ||
        (start === 2 && text.slice(4, 5) !== "") ||
        (start === 3 && text.slice(3, 4) !== "") ||
        (start === 4 && text.slice(2, 3) !== "") ||
        (start === 5 && text.slice(1, 2) !== "") ||
        (start === 6 && text.slice(0, 1) !== ""));
    if (active) {
      if (recv1 || recv2 || recv3 || recv4 || recv5 || recv6) {
        setC1(ch1);
        setC2(ch2);
        setC3(ch3);
        setC4(ch4);
        setC5(ch5);
        setC6(ch6);
        setDistDone(true);
        if (recv1) {
          r2.focus();
        }
        if (recv2) {
          r3.focus();
        }
        if (recv3) {
          r4.focus();
        }
        if (recv4 && length < 5) {
          r4.focus();
        }
        if (recv4 && length >= 5) {
          r5.focus();
        }
        if (recv5 && length < 6) {
          r5.focus();
        }
        if (recv5 && length >= 6) {
          r6.focus();
        }
      }
      // Cleared last: handler locals inline at each use, so a clear above the cell writes would
      // make every `raw`/`start` read below it see the cleared state and distribute nothing.
      setPasteActive(false);
      setPasteCell(1);
      setDistText("");
      setDistFrom(1);
    }
    if (clip.failed && pasteActive) {
      setPasteActive(false);
      setPasteCell(1);
    }
  }, [
    pasteActive,
    pasteCell,
    distText,
    distFrom,
    numeric,
    length,
    c1,
    c2,
    c3,
    c4,
    c5,
    c6,
  ]);
  // The distribution's callbacks: this effect runs in the flush after the distribution wrote the
  // cells, while `distDone` still holds. The flag is cleared here so a later edit never re-fires
  // them; `onChange` fires once for the distribution, `onComplete` once when every drawn cell is
  // filled afterwards.
  useEffect(() => {
    if (distDone) {
      setDistDone(false);
      onChange();
      c1 !== "" &&
        c2 !== "" &&
        c3 !== "" &&
        c4 !== "" &&
        (length < 5 || c5 !== "") &&
        (length < 6 || c6 !== "") &&
        onComplete();
    }
  }, [distDone, c1, c2, c3, c4, c5, c6, length]);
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
              onKeyDown={(e: KeyEvent) => {
                if (e.key === "v" && (e.ctrl || e.meta) && !disabled && !readOnly) {
                  e.preventDefault();
                  setPasteCell(1);
                  setPasteActive(true);
                }
              }}
              onChange={(e: TextChangeEvent) => {
                const v: string = e.value;
                if (v.slice(1, 2) !== "") {
                  setDistFrom(1);
                  setDistText(v);
                } else {
                  setC1(!numeric || "0123456789".includes(v) ? v : c1);
                  if (v !== "") {
                    r2.focus();
                  }
                  onChange();
                  v !== "" &&
                    c2 !== "" &&
                    c3 !== "" &&
                    c4 !== "" &&
                    (length < 5 || c5 !== "") &&
                    (length < 6 || c6 !== "") &&
                    onComplete();
                }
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
              onKeyDown={(e: KeyEvent) => {
                if (e.key === "v" && (e.ctrl || e.meta) && !disabled && !readOnly) {
                  e.preventDefault();
                  setPasteCell(2);
                  setPasteActive(true);
                }
              }}
              onChange={(e: TextChangeEvent) => {
                const v: string = e.value;
                if (v.slice(1, 2) !== "") {
                  setDistFrom(2);
                  setDistText(v);
                } else {
                  setC2(!numeric || "0123456789".includes(v) ? v : c2);
                  if (v !== "") {
                    r3.focus();
                  }
                  onChange();
                  v !== "" &&
                    c1 !== "" &&
                    c3 !== "" &&
                    c4 !== "" &&
                    (length < 5 || c5 !== "") &&
                    (length < 6 || c6 !== "") &&
                    onComplete();
                }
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
              onKeyDown={(e: KeyEvent) => {
                if (e.key === "v" && (e.ctrl || e.meta) && !disabled && !readOnly) {
                  e.preventDefault();
                  setPasteCell(3);
                  setPasteActive(true);
                }
              }}
              onChange={(e: TextChangeEvent) => {
                const v: string = e.value;
                if (v.slice(1, 2) !== "") {
                  setDistFrom(3);
                  setDistText(v);
                } else {
                  setC3(!numeric || "0123456789".includes(v) ? v : c3);
                  if (v !== "") {
                    r4.focus();
                  }
                  onChange();
                  v !== "" &&
                    c1 !== "" &&
                    c2 !== "" &&
                    c4 !== "" &&
                    (length < 5 || c5 !== "") &&
                    (length < 6 || c6 !== "") &&
                    onComplete();
                }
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
              onKeyDown={(e: KeyEvent) => {
                if (e.key === "v" && (e.ctrl || e.meta) && !disabled && !readOnly) {
                  e.preventDefault();
                  setPasteCell(4);
                  setPasteActive(true);
                }
              }}
              onChange={(e: TextChangeEvent) => {
                const v: string = e.value;
                if (v.slice(1, 2) !== "") {
                  setDistFrom(4);
                  setDistText(v);
                } else {
                  setC4(!numeric || "0123456789".includes(v) ? v : c4);
                  if (v !== "" && length > 4) {
                    r5.focus();
                  }
                  onChange();
                  v !== "" &&
                    c1 !== "" &&
                    c2 !== "" &&
                    c3 !== "" &&
                    (length < 5 || c5 !== "") &&
                    (length < 6 || c6 !== "") &&
                    onComplete();
                }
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
              onKeyDown={(e: KeyEvent) => {
                if (e.key === "v" && (e.ctrl || e.meta) && !disabled && !readOnly) {
                  e.preventDefault();
                  setPasteCell(5);
                  setPasteActive(true);
                }
              }}
              onChange={(e: TextChangeEvent) => {
                const v: string = e.value;
                if (v.slice(1, 2) !== "") {
                  setDistFrom(5);
                  setDistText(v);
                } else {
                  setC5(!numeric || "0123456789".includes(v) ? v : c5);
                  if (v !== "" && length > 5) {
                    r6.focus();
                  }
                  onChange();
                  v !== "" &&
                    c1 !== "" &&
                    c2 !== "" &&
                    c3 !== "" &&
                    c4 !== "" &&
                    (length < 6 || c6 !== "") &&
                    onComplete();
                }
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
              onKeyDown={(e: KeyEvent) => {
                if (e.key === "v" && (e.ctrl || e.meta) && !disabled && !readOnly) {
                  e.preventDefault();
                  setPasteCell(6);
                  setPasteActive(true);
                }
              }}
              onChange={(e: TextChangeEvent) => {
                const v: string = e.value;
                if (v.slice(1, 2) !== "") {
                  setDistFrom(6);
                  setDistText(v);
                } else {
                  setC6(!numeric || "0123456789".includes(v) ? v : c6);
                  onChange();
                  v !== "" &&
                    c1 !== "" &&
                    c2 !== "" &&
                    c3 !== "" &&
                    c4 !== "" &&
                    (length < 5 || c5 !== "") &&
                    onComplete();
                }
              }}
            />
          </View>
        )}
      </View>
      {error !== "" && <Text part="field-status" className="tpin-error">{error}</Text>}
    </View>
  );
}

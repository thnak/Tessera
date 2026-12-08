// SPDX-License-Identifier: MIT

// `ComboBox`, the editable select of the Instrument library (docs/specs/components/ComboBox.md,
// ADR-081): a text input plus a popup `listbox` of `SelectOption`s (SelectOption.tsx) on the overlay
// host, anchored to the field the component owns. The text is free: typing edits it and clears the
// chosen option; choosing an option writes its label into the input, reports its 1-based position
// through `onChange(index: int)` (0 when the text is edited by hand; a string is not a callback
// payload in V1, #1091) and closes the popup. ArrowDown in the input or a click on the chevron button
// opens it; focus then moves into the listbox (a `focusGroup="vertical"` with `typeahead`: arrows
// rove, Home and End jump), returns to where it was on close, and Escape, an outside press and a
// blur dismiss it.
//
// BLOCKER (spec section 9): the popup lists every option and does not narrow while the user types,
// because the expression language has no string match (`startsWith`/`includes` are open in
// ir-v1-expr.md section 14, array indexing is rejected). The one-line change when one exists is the
// `display` of each row (see `shown` in the spec). The role `combobox` is not a token either, so
// the field is a `textbox` and the chevron a `button` named "<label> options".
//
// Parts: `tcbx`, `tcbx-label`, `tcbx-field`, `tcbx-input`, `tcbx-toggle`, from `combobox.css`; the
// popup and rows reuse `tsel-popup`, `tsel-opt` from `select.css`, which must be registered too.

import { KeyEvent, length, TextChangeEvent, useRef, useState } from "tessera";
import { SelectOption } from "./SelectOption";

export type ComboBoxProps = {
  label: string;
  options?: string[];
  disabledOptions?: int[];
  defaultText?: string;
  placeholder?: string;
  disabled?: boolean;
  onChange?: (index: int) => void;
};

export function ComboBox({
  label,
  options = [],
  disabledOptions = [],
  defaultText = "",
  placeholder = "",
  disabled = false,
  onChange,
}: ComboBoxProps) {
  const [open, setOpen] = useState<bool>(false);
  const [text, setText] = useState<string>(defaultText);
  const [chosen, setChosen] = useState<int>(0);
  const fieldRef = useRef<View>(null);
  return (
    <View className={`tcbx ${open ? "tcbx-open" : "tcbx-closed"} ${disabled ? "tcbx-disabled" : "tcbx-enabled"}`}>
      <Text part="field-label" className="tcbx-label">{label}</Text>
      <View ref={fieldRef} className="tcbx-field">
        <TextInput
          className="tcbx-input"
          aria-label={label}
          value={text}
          placeholder={placeholder}
          disabled={disabled}
          aria-disabled={disabled}
          onChange={(e: TextChangeEvent) => {
            setText(e.value);
            setChosen(0);
          }}
          onKeyDown={(e: KeyEvent) => e.key === "ArrowDown" && !disabled && setOpen(true)}
        />
        <View
          role="button"
          tabIndex={0}
          aria-label={label + " options"}
          aria-expanded={open ? "true" : "false"}
          aria-disabled={disabled}
          className="tcbx-toggle"
          onClick={() => !disabled && setOpen(!open)}
        >
          <Text aria-hidden={true}>v</Text>
        </View>
      </View>
      <Overlay
        open={open && !disabled}
        anchor={fieldRef}
        layer="overlay"
        side="bottom"
        align="start"
        gap={4}
        focus="content"
        id="listbox"
        onDismiss={() => setOpen(false)}
      >
        <View
          role="listbox"
          aria-label={label}
          focusGroup="vertical"
          typeahead
          className="tsel-popup"
        >
          {options.map((option, i) => (
            <SelectOption
              key={i}
              label={option}
              selected={i + 1 === chosen}
              disabled={length(disabledOptions.filter((d) => d === i + 1)) > 0}
              onSelect={() => {
                setText(option);
                setChosen(i + 1);
                onChange(i + 1);
                setOpen(false);
              }}
            />
          ))}
        </View>
      </Overlay>
    </View>
  );
}

// SPDX-License-Identifier: MIT

// `ComboBox`, the editable select of the Instrument library (docs/specs/components/ComboBox.md,
// ADR-081): a text input plus a popup `listbox` of `SelectOption`s (SelectOption.tsx) on the overlay
// host, anchored to the field the component owns. The text is free: typing edits it, clears the
// chosen option and — while the query is non-empty — opens the popup without taking focus (the
// Overlay is `focus="first"`: opening never steals it, so the user keeps typing; clearing the text
// closes it). Choosing an option writes its label into the input, reports its 1-based position
// through `onChange(index: int)` (0 when the text is edited by hand; a string is not a callback
// payload in V1, #1091) and closes the popup. ArrowDown in the input or a click on the chevron button
// opens it; ArrowDown also moves focus into the listbox (a `focusGroup="vertical"` with
// `typeahead`: arrows rove, Home and End jump), which returns to the input on close, and Escape, an
// outside press and a blur dismiss it. There is no `aria-activedescendant`: while the popup is open
// on typing the input keeps focus and the listbox is pointer-only until ArrowDown moves in.
//
// Filtering (ADR-100): while the text was typed by hand (`chosen` is 0) a row whose label does not
// contain the text, compared case-insensitively with `includes`, gets `tsel-opt-hidden`
// (`display: none`), which takes it out of layout, focus and the accessibility tree. Rows are
// hidden rather than filtered out of the list so the position reported by `onChange` and the
// positions of `disabledOptions` stay those of `options`. The role `combobox` is not a token, so
// the field is a `textbox` and the chevron a `button` named "<label> options" with
// `aria-haspopup="listbox"`.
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
            setOpen(e.value !== "" && !disabled);
          }}
          onKeyDown={(e: KeyEvent) => {
            if (e.key === "ArrowDown" && !disabled) {
              setOpen(true);
              focusFirst();
            }
          }}
        />
        <View
          role="button"
          tabIndex={0}
          aria-label={label + " options"}
          aria-expanded={open ? "true" : "false"}
          aria-haspopup="listbox"
          aria-disabled={disabled}
          className="tcbx-toggle"
          onClick={() => {
            if (!disabled) {
              setOpen(!open);
              if (!open) {
                focusFirst();
              }
            }
          }}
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
        focus="first"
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
              hidden={chosen === 0 && !option.toLowerCase().includes(text.toLowerCase())}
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

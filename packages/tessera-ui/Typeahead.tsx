// SPDX-License-Identifier: MIT

// `Typeahead`, the search-as-you-type picker of the Instrument library (docs/specs/components/
// Typeahead.md, ADR-064 tier 5, ADR-081). It is the `ComboBox` engine contract (text input plus a
// popup `listbox` of `SelectOption`s on the overlay host, filtered by `includes`, ADR-100) with the
// parts a result picker adds: a `loading` Spinner, a clear button, an empty state when nothing
// matches, and a chosen state that shows the picked result as a token in the field.
//
// Choosing a row writes its label into the input, reports its 1-based position through
// `onChange(index: int)` and closes the popup; editing the text clears the choice. The clear button
// empties the text and the choice and calls `onClear`. `onQueryChange(query)` reports the text the
// user typed (and "" after a clear), so a caller can load `options` for it; choosing a row is not a
// query. Typing a non-empty query opens the popup while focus stays in the input (the Overlay
// is `focus="first"`: opening takes no focus, so the user keeps typing); clearing the text closes
// it. ArrowDown in the input opens the popup (when closed) and moves focus into the listbox
// (`focusGroup="vertical"` with `typeahead`: arrows rove, Home and End jump, a typed letter jumps
// to the next row starting with it); closing returns focus to the input. There is no
// `aria-activedescendant`: while the popup is open on typing the input keeps focus and the listbox
// is pointer-only until ArrowDown moves in, so row navigation is by focus, not by description.
//
// Result groups: `groups` runs parallel to `options` and is read by position (list indexing, ADR-134; a
// missing entry reads ""). The rows of one group are adjacent, and a heading with the group name is
// drawn above the first row of each run; it hides while the text matches no row of its run.
//
// Parts: `ttyp`, `ttyp-label`, `ttyp-field`, `ttyp-input`, `ttyp-clear`, `ttyp-entry`, `ttyp-group`,
// `ttyp-empty`
// from `typeahead.css`; the popup and rows reuse `tsel-popup` and `tsel-opt` from `select.css`, which
// must be registered too.
//
// Accessibility: a `textbox` named by `label`; the clear control is a `button` named `clearLabel`; the
// popup is a `listbox` named by `label`; the empty state is a `status` text; the Spinner is a
// `progressbar` named "Loading".

import { KeyEvent, length, TextChangeEvent, useRef, useState } from "tessera";
import { SelectOption } from "./SelectOption";
import { Spinner } from "./Spinner";

export type TypeaheadProps = {
  label: string;
  options?: string[];
  groups?: string[];
  disabledOptions?: int[];
  defaultText?: string;
  placeholder?: string;
  emptyText?: string;
  clearLabel?: string;
  loading?: boolean;
  disabled?: boolean;
  onChange?: (index: int) => void;
  onQueryChange?: (query: string) => void;
  onClear?: () => void;
};

export function Typeahead({
  label,
  options = [],
  groups = [],
  disabledOptions = [],
  defaultText = "",
  placeholder = "",
  emptyText = "No results",
  clearLabel = "Clear",
  loading = false,
  disabled = false,
  onChange,
  onQueryChange,
  onClear,
}: TypeaheadProps) {
  const [open, setOpen] = useState<bool>(false);
  const [text, setText] = useState<string>(defaultText);
  const [chosen, setChosen] = useState<int>(0);
  const fieldRef = useRef<View>(null);
  return (
    <View className={`ttyp ${open ? "ttyp-open" : "ttyp-closed"} ${chosen > 0 ? "ttyp-chosen" : "ttyp-free"} ${disabled ? "ttyp-disabled" : "ttyp-enabled"}`}>
      <Text part="field-label" className="ttyp-label">{label}</Text>
      <View ref={fieldRef} className="ttyp-field">
        <TextInput
          className="ttyp-input"
          aria-label={label}
          aria-haspopup="listbox"
          aria-expanded={open ? "true" : "false"}
          value={text}
          placeholder={placeholder}
          disabled={disabled}
          aria-disabled={disabled}
          onChange={(e: TextChangeEvent) => {
            setText(e.value);
            setChosen(0);
            setOpen(e.value !== "" && !disabled);
            onQueryChange(e.value);
          }}
          onKeyDown={(e: KeyEvent) => {
            if (e.key === "ArrowDown" && !disabled) {
              setOpen(true);
              focusFirst();
            }
          }}
        />
        {loading && <Spinner label="Loading" size="sm" />}
        {text !== "" && !disabled && (
          <View
            role="button"
            tabIndex={0}
            aria-label={clearLabel}
            className="ttyp-clear"
            onClick={() => {
              setText("");
              setChosen(0);
              setOpen(false);
              onQueryChange("");
              onClear();
            }}
          >
            <Text aria-hidden={true}>×</Text>
          </View>
        )}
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
            <View key={i} className="ttyp-entry">
              {groups[i] !== "" && groups[i - 1] !== groups[i] && (
                chosen > 0 ||
                  length(
                    options.slice(i, i + length(groups.filter((g) => g === groups[i]))).filter((
                      o
                    ) => o.toLowerCase().includes(text.toLowerCase()))
                  ) > 0
              ) && <Text aria-hidden={true} className="ttyp-group">{groups[i]}</Text>}
              <SelectOption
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
            </View>
          ))}
          {chosen === 0 && length(
            options.filter((o) => o.toLowerCase().includes(text.toLowerCase()))
          ) === 0 && <Text role="status" className="ttyp-empty">{emptyText}</Text>}
        </View>
      </Overlay>
    </View>
  );
}

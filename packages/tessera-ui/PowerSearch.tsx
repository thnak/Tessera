// SPDX-License-Identifier: MIT

// `PowerSearch`, the token-based filter bar (docs/specs/components/PowerSearch.md, ADR-064 tier 5):
// committed filters show as removable tokens in a row, followed by the search input where the next
// one is typed. Pressing Enter commits the input text as a token ("status:open", "bug"), a click on a
// token's main button moves it back into the input to be edited (the filter editor), its trailing
// button removes it, and "Clear all" empties the row. `fields` are optional suggested filter names:
// each is a quick button that prefills the input with "<field>:" so the user types only the value.
//
// The tokens are a `string[]` state, immutable React-style: `setTokens([...tokens, text])` to add,
// `setTokens(tokens.filter(...))` to remove (ADR-111 item 3). A string or list is not a callback payload
// in V1 (#1091), so `onChange(count)` reports the number of tokens after each change and the caller
// keeps its own copy of the text it cares about. There is no seed from a prop (an array state initial
// must hold literals, jsx-subset-v1 section 8.3): the row starts empty. A duplicate of an existing token is
// still added; the caller de-duplicates.
//
// Accessibility: a `group` named by `label` holding a `list` of tokens (each a `listitem`), a `textbox`
// named by `label`, and `button`s; a polite live region announces "<n> filters" after a change. Parts:
// `tps`, `tps-label`, `tps-field`, `tps-tokens`, `tps-input`, `tps-fields`, `tps-field-btn`,
// `tps-clear`, `tps-status` from `powersearch.css`; tokens are `PowerSearchToken`'s. Not built (spec
// section 9): the end-content slot and the touch sheet.

import { KeyEvent, TextChangeEvent, useState } from "tessera";
import { PowerSearchToken } from "./PowerSearchToken";

export type PowerSearchProps = {
  label: string;
  fields?: string[];
  placeholder?: string;
  clearLabel?: string;
  disabled?: boolean;
  onChange?: (count: int) => void;
};

export function PowerSearch({
  label,
  fields = [],
  placeholder = "Search or add a filter",
  clearLabel = "Clear all",
  disabled = false,
  onChange,
}: PowerSearchProps) {
  const [tokens, setTokens] = useState<string[]>([]);
  const [text, setText] = useState<string>("");
  return (
    <View
      role="group"
      aria-label={label}
      className={`tps ${disabled ? "tps-disabled" : "tps-enabled"}`}
    >
      <Text part="field-label" className="tps-label">{label}</Text>
      <View className="tps-field">
        <View role="list" aria-label={label + " filters"} className="tps-tokens">
          {tokens.map((token, i) => (
            <View key={i} role="listitem" className="tps-item">
              <PowerSearchToken
                label={token}
                disabled={disabled}
                onEdit={() => {
                  setText(token);
                  setTokens(tokens.filter((t) => t !== token));
                  onChange(tokens.length - 1);
                }}
                onRemove={() => {
                  setTokens(tokens.filter((t) => t !== token));
                  onChange(tokens.length - 1);
                }}
              />
            </View>
          ))}
        </View>
        <TextInput
          className="tps-input"
          aria-label={label}
          value={text}
          placeholder={placeholder}
          disabled={disabled}
          aria-disabled={disabled}
          onChange={(e: TextChangeEvent) => setText(e.value)}
          onKeyDown={(e: KeyEvent) => {
            if (e.key === "Enter" && text !== "" && !disabled) {
              setTokens([...tokens, text]);
              setText("");
              onChange(tokens.length + 1);
            }
          }}
        />
        {tokens.length > 0 && !disabled && (
          <View
            role="button"
            tabIndex={0}
            aria-label={clearLabel}
            className="tps-clear"
            onClick={() => {
              setTokens([]);
              onChange(0);
            }}
          >
            <Text>{clearLabel}</Text>
          </View>
        )}
      </View>
      {fields.length > 0 && (
        <View className="tps-fields">
          {fields.map((field, i) => (
            <View
              key={i}
              role="button"
              tabIndex={0}
              aria-label={"Filter by " + field}
              aria-disabled={disabled}
              className="tps-field-btn"
              onClick={() => !disabled && setText(field + ":")}
            >
              <Text>{field}</Text>
            </View>
          ))}
        </View>
      )}
      <Text aria-live="polite" className="tps-status">{`${tokens.length} filters`}</Text>
    </View>
  );
}

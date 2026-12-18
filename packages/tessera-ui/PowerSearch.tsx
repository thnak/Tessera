// SPDX-License-Identifier: MIT

// `PowerSearch`, the token-based filter bar (docs/specs/components/PowerSearch.md, ADR-064 tier 5):
// committed filters show as removable tokens in a row, followed by the search input where the next
// one is typed. Pressing Enter commits the input text as a token ("status:open", "bug"), a click on a
// token's main button moves it back into the input to be edited (the filter editor), its trailing
// button removes it, and "Clear all" empties the row. `onChange(count)` runs before the state write so
// the count reads the pre-change list under both React semantics and the eager runtime. `fields` are
// optional suggested filter names:
// each is a quick button that prefills the input with "<field>:" so the user types only the value.
//
// A touch layout passes `sheet={true}` (issue #1618): the bar collapses to a trigger button that
// opens the same token field, input, field buttons and live count in a modal bottom sheet
// (`<Overlay layer="modal" side="bottom">`) under a heading. The default stays the inline bar; the
// caller picks the variant from its layout instead of the component assuming the input form.
//
// The tokens are a `string[]` state, immutable React-style: `setTokens([...tokens, text])` to add,
// `setTokens(tokens.filter(...))` to remove (ADR-111 item 3). A string or list is not a callback payload
// in V1 (#1091), so `onChange(count)` reports the number of tokens after each change and the caller
// keeps its own copy of the text it cares about. There is no seed from a prop: the row starts empty.
// A duplicate of an existing token is still added; the caller de-duplicates.
//
// Accessibility: a `group` named by `label` holding a `list` of tokens (each a `listitem`), a `textbox`
// named by `label`, and `button`s; a polite live region announces "<n> filters" after a change.
// Parts: `tps`, `tps-label`, `tps-bar`, `tps-field`, `tps-tokens`, `tps-input`, `tps-fields`,
// `tps-field-btn`, `tps-clear`, `tps-status`, `tps-sheet-trigger`, `tps-chevron`, `tps-value`,
// `tps-placeholder`, `tps-sheet`, `tps-sheet-heading` from `powersearch.css`; tokens are
// `PowerSearchToken`'s. Not built (spec section 9): the end-content slot and the typed filter editor.

import { KeyEvent, TextChangeEvent, useState } from "tessera";
import { PowerSearchToken } from "./PowerSearchToken";

export type PowerSearchProps = {
  label: string;
  fields?: string[];
  placeholder?: string;
  clearLabel?: string;
  disabled?: boolean;
  sheet?: boolean;
  onChange?: (count: int) => void;
};

export function PowerSearch({
  label,
  fields = [],
  placeholder = "Search or add a filter",
  clearLabel = "Clear all",
  disabled = false,
  sheet = false,
  onChange,
}: PowerSearchProps) {
  const [tokens, setTokens] = useState<string[]>([]);
  const [text, setText] = useState<string>("");
  const [open, setOpen] = useState<bool>(false);
  return (
    <View
      role="group"
      aria-label={label}
      className={`tps ${disabled ? "tps-disabled" : "tps-enabled"}`}
    >
      {sheet ? (
        <View
          role="button"
          tabIndex={0}
          aria-label={label}
          aria-expanded={open ? "true" : "false"}
          aria-haspopup="dialog"
          aria-disabled={disabled}
          className="tps-sheet-trigger"
          onClick={() => !disabled && setOpen(!open)}
          onKeyDown={(e: KeyEvent) =>
            (e.key === "ArrowDown" || e.key === "ArrowUp") && !disabled && setOpen(true)}
        >
          <View aria-live="polite" className="tps-value">
            {tokens.length === 0 && <Text className="tps-placeholder">{placeholder}</Text>}
            {tokens.length > 0 && <Text>{`${tokens.length} filters`}</Text>}
          </View>
          <Text className="tps-chevron" aria-hidden={true}>v</Text>
        </View>
      ) : (
        <View className="tps-bar">
          <Text part="field-label" className="tps-label">{label}</Text>
          <View className="tps-field">
            <View role="list" aria-label={label + " filters"} className="tps-tokens">
              {tokens.map((token, i) => (
                <View key={i} role="listitem" className="tps-item">
                  <PowerSearchToken
                    label={token}
                    disabled={disabled}
                    onEdit={() => {
                      onChange(tokens.length - 1);
                      setText(token);
                      setTokens(tokens.filter((t) => t !== token));
                    }}
                    onRemove={() => {
                      onChange(tokens.length - 1);
                      setTokens(tokens.filter((t) => t !== token));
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
                  onChange(tokens.length + 1);
                  setTokens([...tokens, text]);
                  setText("");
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
                  onChange(0);
                  setTokens([]);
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
      )}
      <Overlay
        open={open && !disabled && sheet}
        layer="modal"
        side="bottom"
        align="center"
        focus="content"
        dismissOnOutside={true}
        id="sheet"
        onDismiss={() => setOpen(false)}
      >
        <View role="region" aria-label={label} className="tps-sheet">
          <View role="heading" aria-level={2} className="tps-sheet-heading">
            <Text>{label}</Text>
          </View>
          <View className="tps-field">
            <View role="list" aria-label={label + " filters"} className="tps-tokens">
              {tokens.map((token, i) => (
                <View key={i} role="listitem" className="tps-item">
                  <PowerSearchToken
                    label={token}
                    disabled={disabled}
                    onEdit={() => {
                      onChange(tokens.length - 1);
                      setText(token);
                      setTokens(tokens.filter((t) => t !== token));
                    }}
                    onRemove={() => {
                      onChange(tokens.length - 1);
                      setTokens(tokens.filter((t) => t !== token));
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
                  onChange(tokens.length + 1);
                  setTokens([...tokens, text]);
                  setText("");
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
                  onChange(0);
                  setTokens([]);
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
      </Overlay>
    </View>
  );
}

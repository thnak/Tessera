// SPDX-License-Identifier: MIT

// `Tokenizer`, the multi-value token entry of the Instrument library (docs/specs/components/
// Tokenizer.md, ADR-064 tier 5, ADR-081): a row of removable tokens, a search input and a popup
// `listbox` of suggestions on the overlay host. It is controlled, because the tokens are the
// caller's data: `tokens` and `suggestions` are string lists the caller owns, and the three callbacks
// carry scalar payloads only (a string is not a callback payload in V1, #1091): `onAdd(index)` is the
// 1-based position of the chosen suggestion, `onRemove(index)` the 1-based position of the removed
// token, and `onClear` the clear-all button. Free-text tokens (create on Enter) need a string payload
// and are a follow-up (the spec, section 9).
//
// ArrowDown in the input opens the popup and focus moves into the listbox (`focusGroup="vertical"`
// with `typeahead`); typing narrows the rows with a case-insensitive `includes` (ADR-100, hidden rows
// keep their positions). Choosing a row clears the text, closes the popup and calls `onAdd`. A
// `loading` flag shows a Spinner and a non-empty `tokens` shows a clear-all button, both in the end
// lane. Backspace in an empty input reports the removal of the last token. `endContent` is a named slot
// (ADR-131) drawn after the clear button. Parts: `ttk`, `ttk-label`, `ttk-field`, `ttk-tokens`,
// `ttk-input`, `ttk-clear`, `ttk-end` from
// `tokenizer.css` (the token chip classes are `ttk-token*`, TokenizerToken.tsx); the popup and rows
// reuse `tsel-popup` and `tsel-opt` from `select.css`, which must be registered too.
//
// Accessibility: a `group` named `label` for the token row; the input is a `textbox` named by `label`
// with `aria-haspopup="listbox"`; each remove control is a `button` ("Remove Bug"); clear-all is a
// `button` named `clearLabel`; the popup is a `listbox` named by `label`.

import { KeyEvent, length, TextChangeEvent, useRef, useState } from "tessera";
import type { ReactNode } from "react";
import { SelectOption } from "./SelectOption";
import { Spinner } from "./Spinner";
import { TokenizerToken } from "./TokenizerToken";

export type TokenizerProps = {
  label: string;
  tokens?: string[];
  suggestions?: string[];
  placeholder?: string;
  removeLabel?: string;
  clearLabel?: string;
  loading?: boolean;
  disabled?: boolean;
  endContent?: ReactNode;
  onAdd?: (index: int) => void;
  onRemove?: (index: int) => void;
  onClear?: () => void;
};

export function Tokenizer({
  label,
  tokens = [],
  suggestions = [],
  placeholder = "",
  removeLabel = "Remove",
  clearLabel = "Clear all",
  loading = false,
  disabled = false,
  endContent,
  onAdd,
  onRemove,
  onClear,
}: TokenizerProps) {
  const [open, setOpen] = useState<bool>(false);
  const [text, setText] = useState<string>("");
  const fieldRef = useRef<View>(null);
  return (
    <View className={`ttk ${open ? "ttk-open" : "ttk-closed"} ${disabled ? "ttk-disabled" : "ttk-enabled"}`}>
      <Text part="field-label" className="ttk-label">{label}</Text>
      <View ref={fieldRef} className="ttk-field">
        <View role="group" aria-label={label} className="ttk-tokens">
          {tokens.map((token, i) => (
            <TokenizerToken
              key={i}
              label={token}
              removeLabel={removeLabel}
              disabled={disabled}
              onRemove={() => onRemove(i + 1)}
            />
          ))}
          <TextInput
            className="ttk-input"
            aria-label={label}
            aria-haspopup="listbox"
            aria-expanded={open ? "true" : "false"}
            value={text}
            placeholder={placeholder}
            disabled={disabled}
            aria-disabled={disabled}
            onChange={(e: TextChangeEvent) => setText(e.value)}
            onKeyDown={(e: KeyEvent) => {
              if (e.key === "ArrowDown" && !disabled) {
                setOpen(true);
              }
              if (e.key === "Backspace" && !disabled && text === "" && length(tokens) > 0) {
                onRemove(length(tokens));
              }
            }}
          />
        </View>
        {loading && <Spinner label="Loading" size="sm" />}
        {length(tokens) > 0 && !disabled && (
          <View
            role="button"
            tabIndex={0}
            aria-label={clearLabel}
            className="ttk-clear"
            onClick={() => onClear()}
          >
            <Text aria-hidden={true}>×</Text>
          </View>
        )}
        {endContent && <View className="ttk-end">{endContent}</View>}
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
          {suggestions.map((suggestion, i) => (
            <SelectOption
              key={i}
              label={suggestion}
              hidden={!suggestion.toLowerCase().includes(text.toLowerCase())}
              onSelect={() => {
                setText("");
                setOpen(false);
                onAdd(i + 1);
              }}
            />
          ))}
        </View>
      </Overlay>
    </View>
  );
}

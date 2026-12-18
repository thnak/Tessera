// SPDX-License-Identifier: MIT

// `TransferList`, the dual-list picker (docs/specs/components/TransferList.md, ADR-064 tier 5): an
// "Available" column and a "Selected" column over one closed list; activating a row moves it across,
// the bulk buttons move every row, and an optional search narrows both columns. It is the pattern for
// "choose many of a long list and see what you chose" (roles for a user, columns for a table).
//
// The chosen set is a `Set<string>` of the item texts, immutable React-style (ADR-111 item 4), so an
// item text MUST be unique within `items`; a duplicate moves with its twin. A string is not a callback
// payload in V1 (#1091), so `onChange(position)` reports the 1-based position of the row that moved
// (0 for a bulk move) and the caller keeps its own copy. There is no seed prop: the set state starts
// empty, though a `Set` initial can now be built at run time (`new Set(items)`, jsx-subset-v1 section
// 8.3), so both columns start with everything available. Both columns draw every item and hide the
// ones that belong to the other (`ttl-row-hidden`), so a move changes a class, never the loop; the
// selected column therefore keeps the order of `items` (reordering needs a second state and a column
// that iterates it, spec section 9).
//
// `footer` adds Apply and Cancel: moves edit a draft, Apply commits it (`onApply(count)`), Cancel
// restores the last applied set (`onCancel()`). Without it every move is final. A polite live region
// announces "<n> of <m> selected" after each move. Accessibility: a `group` named by `label`; each
// column is a roving `listbox` (one tab stop, arrows, typeahead) of `option` rows. Parts: `ttl`,
// `ttl-search`, `ttl-columns`, `ttl-col`, `ttl-col-head`, `ttl-list`, `ttl-actions`, `ttl-status`,
// `ttl-footer` from `transferlist.css`; rows are `TransferListRow`'s.

import { length, TextChangeEvent, useState } from "tessera";
import { Button } from "./Button";
import { TransferListRow } from "./TransferListRow";

export type TransferListProps = {
  label: string;
  items?: string[];
  availableLabel?: string;
  selectedLabel?: string;
  searchable?: boolean;
  footer?: boolean;
  applyLabel?: string;
  cancelLabel?: string;
  disabled?: boolean;
  onChange?: (position: int) => void;
  onApply?: (count: int) => void;
  onCancel?: () => void;
};

export function TransferList({
  label,
  items = [],
  availableLabel = "Available",
  selectedLabel = "Selected",
  searchable = true,
  footer = false,
  applyLabel = "Apply",
  cancelLabel = "Cancel",
  disabled = false,
  onChange,
  onApply,
  onCancel,
}: TransferListProps) {
  const [chosen, setChosen] = useState<Set < string>>(new Set());
  const [applied, setApplied] = useState<Set < string>>(new Set());
  const [query, setQuery] = useState<string>("");
  return (
    <View
      role="group"
      aria-label={label}
      className={`ttl ${disabled ? "ttl-disabled" : "ttl-enabled"}`}
    >
      {searchable && (
        <TextInput
          className="ttl-search"
          aria-label={label + " search"}
          value={query}
          placeholder="Search"
          disabled={disabled}
          aria-disabled={disabled}
          onChange={(e: TextChangeEvent) => setQuery(e.value)}
        />
      )}
      <View className="ttl-columns">
        <View className="ttl-col">
          <Text className="ttl-col-head">{availableLabel}</Text>
          <View
            role="listbox"
            aria-label={availableLabel}
            focusGroup="vertical"
            typeahead
            className="ttl-list"
          >
            {items.map((item, i) => (
              <TransferListRow
                key={i}
                label={item}
                direction="add"
                actionLabel="+"
                disabled={disabled}
                hidden={chosen.has(item) || !item.toLowerCase().includes(query.toLowerCase())}
                onMove={() => {
                  setChosen(new Set([...chosen, item]));
                  onChange(i + 1);
                }}
              />
            ))}
          </View>
        </View>
        <View className="ttl-actions">
          <View
            role="button"
            tabIndex={0}
            aria-label={"Add all to " + selectedLabel}
            aria-disabled={disabled}
            className="ttl-bulk"
            onClick={() => {
              if (!disabled) {
                setChosen(new Set(items));
                onChange(0);
              }
            }}
          >
            <Text aria-hidden={true}>{">>"}</Text>
          </View>
          <View
            role="button"
            tabIndex={0}
            aria-label={"Remove all from " + selectedLabel}
            aria-disabled={disabled}
            className="ttl-bulk"
            onClick={() => {
              if (!disabled) {
                setChosen(new Set());
                onChange(0);
              }
            }}
          >
            <Text aria-hidden={true}>{"<<"}</Text>
          </View>
        </View>
        <View className="ttl-col">
          <Text className="ttl-col-head">{selectedLabel}</Text>
          <View
            role="listbox"
            aria-label={selectedLabel}
            focusGroup="vertical"
            typeahead
            className="ttl-list"
          >
            {items.map((item, i) => (
              <TransferListRow
                key={i}
                label={item}
                direction="remove"
                actionLabel="-"
                disabled={disabled}
                hidden={!chosen.has(item) || !item.toLowerCase().includes(query.toLowerCase())}
                onMove={() => {
                  setChosen(new Set(chosen.filter((v) => v !== item)));
                  onChange(i + 1);
                }}
              />
            ))}
          </View>
        </View>
      </View>
      <Text aria-live="polite" className="ttl-status">
        {`${chosen.length} of ${length(items)} selected`}
      </Text>
      {footer && (
        <View className="ttl-footer">
          <Button
            label={cancelLabel}
            variant="secondary"
            size="sm"
            disabled={disabled}
            onPress={() => {
              setChosen(applied);
              onCancel();
            }}
          >
            <Text>{cancelLabel}</Text>
          </Button>
          <Button
            label={applyLabel}
            size="sm"
            disabled={disabled}
            onPress={() => {
              setApplied(chosen);
              onApply(chosen.length);
            }}
          >
            <Text>{applyLabel}</Text>
          </Button>
        </View>
      )}
    </View>
  );
}

// SPDX-License-Identifier: MIT

// `TransferList`, the dual-list picker (docs/specs/components/TransferList.md, ADR-064 tier 5): an
// "Available" column and a "Selected" column over one closed list; activating a row moves it across,
// the bulk buttons move every row, an optional search narrows both columns, and the selected rows can
// be reordered. It is the pattern for "choose many of a long list and see what you chose" (roles for
// a user, columns for a table).
//
// The chosen list is a `string[]` of item texts in chosen order, immutable React-style (ADR-111
// item 4), so an item text MUST be unique within `items`. A string is not a callback payload in V1
// (#1091), so `onChange(position)` reports the 1-based position of the row in the column it moved
// from (its new position for a reorder; 0 for a bulk move) and the caller keeps its own copy.
// `defaultValue` seeds the chosen and applied lists. The Available column draws every item and hides
// the chosen ones (`ttl-row-hidden`); the Selected column iterates the chosen list, so a move changes
// a class in Available and adds or removes a row in Selected, and the row's key is its text.
//
// Reordering: the selected row carries Move up and Move down buttons that swap it with its neighbour
// in the chosen list (`slice` and spread, JSX subset section 8.3) and report its new position. Search
// hides the reorder controls because the visible neighbours need not be adjacent in the chosen list.
//
// `footer` adds Apply and Cancel: moves edit a draft, Apply commits it (`onApply(count)`), Cancel
// restores the last applied set and order (`onCancel()`). Without it every move is final. A polite
// live region announces "<n> of <m> selected" after each move. Accessibility: a `group` named by
// `label`; each column is a roving `listbox` (one tab stop, arrows, typeahead) of `option` rows.
// Parts: `ttl`, `ttl-search`, `ttl-columns`, `ttl-col`, `ttl-col-head`, `ttl-list`, `ttl-row-reorder`,
// `ttl-row-move`, `ttl-actions`, `ttl-status`, `ttl-footer` from `transferlist.css`; rows are
// `TransferListRow`'s.

import { length, TextChangeEvent, useState } from "tessera";
import { Button } from "./Button";
import { TransferListRow } from "./TransferListRow";

export type TransferListProps = {
  label: string;
  items?: string[];
  defaultValue?: string[];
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
  defaultValue = [],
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
  const [chosen, setChosen] = useState<string[]>(new Set(defaultValue));
  const [applied, setApplied] = useState<string[]>(new Set(defaultValue));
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
                key={item}
                label={item}
                direction="add"
                actionLabel="+"
                disabled={disabled}
                hidden={chosen.includes(item) || !item.toLowerCase().includes(query.toLowerCase())}
                onMove={() => {
                  setChosen([...chosen, item]);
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
            {chosen.map((item, i) => (
              <TransferListRow
                key={item}
                label={item}
                direction="remove"
                actionLabel="-"
                disabled={disabled}
                hidden={!item.toLowerCase().includes(query.toLowerCase())}
                reorderable={query === ""}
                first={i === 0}
                last={i + 1 === chosen.length}
                onMoveUp={() => {
                  setChosen([
                    ...chosen.slice(0, i - 1),
                    item,
                    chosen[i - 1],
                    ...chosen.slice(i + 1),
                  ]);
                  onChange(i);
                }}
                onMoveDown={() => {
                  setChosen([
                    ...chosen.slice(0, i),
                    chosen[i + 1],
                    item,
                    ...chosen.slice(i + 2),
                  ]);
                  onChange(i + 2);
                }}
                onMove={() => {
                  setChosen(chosen.filter((v) => v !== item));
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

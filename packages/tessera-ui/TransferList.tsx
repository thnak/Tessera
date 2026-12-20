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
// `defaultValue` seeds the chosen and applied lists. With `controlled` the caller owns the applied
// list through `value` (item texts) and updates it from `onApply(count)`/its own data; the component
// keeps its draft internally (seeded from `value` when controlled, else `defaultValue`).
// `disabledItems` lists 1-based positions in `items` that cannot be moved, reordered or moved by a
// bulk action; a reorder also stops at a disabled neighbour so the disabled row never shifts. The
// optional `addIcon`, `removeIcon`, `moveUpIcon` and `moveDownIcon` props are icon names from the
// caller's data (`Icon` names); when empty the ASCII/text glyphs are drawn. The Available column
// draws every item and hides the chosen ones (`xfl-row-hidden`); the Selected column iterates the
// chosen list, so a move changes a class in Available and adds or removes a row in Selected, and
// the row's key is its text.
//
// Reordering: the selected row carries Move up and Move down buttons that swap it with its neighbour
// in the chosen list (`slice` and spread, JSX subset section 8.3) and report its new position. Search
// hides the reorder controls because the visible neighbours need not be adjacent in the chosen list.
//
// `footer` adds Apply and Cancel: moves edit a draft, Apply commits it (`onApply(count)`), Cancel
// restores the last applied set and order (`onCancel()`). Without it every move is final. A polite
// live region announces "<n> of <m> selected" after each move. Accessibility: a `group` named by
// `label`; each column is a roving `listbox` (one tab stop, arrows, typeahead) of `option` rows.
// Parts: `xfl`, `xfl-search`, `xfl-columns`, `xfl-col`, `xfl-col-head`, `xfl-list`, `xfl-actions`,
// `xfl-bulk`, `xfl-status`, `xfl-footer` from `transferlist.css`; rows are `TransferListRow`'s
// (`xfl-row*`).

import { length, TextChangeEvent, useState } from "tessera";
import { Button } from "./Button";
import { Icon } from "./Icon";
import { TransferListRow } from "./TransferListRow";

export type TransferListProps = {
  label: string;
  items?: string[];
  defaultValue?: string[];
  value?: string[];
  controlled?: boolean;
  disabledItems?: int[];
  addIcon?: string;
  removeIcon?: string;
  moveUpIcon?: string;
  moveDownIcon?: string;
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
  value = [],
  controlled = false,
  disabledItems = [],
  addIcon = "",
  removeIcon = "",
  moveUpIcon = "",
  moveDownIcon = "",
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
  const [chosen, setChosen] = useState<string[]>(new Set(controlled ? value : defaultValue));
  const [ownApplied, setOwnApplied] = useState<string[]>(new Set(defaultValue));
  const [query, setQuery] = useState<string>("");
  const applied = controlled ? value : ownApplied;
  return (
    <View
      role="group"
      aria-label={label}
      className={`xfl ${disabled ? "xfl-disabled" : "xfl-enabled"}`}
    >
      {searchable && (
        <TextInput
          className="xfl-search"
          aria-label={label + " search"}
          value={query}
          placeholder="Search"
          disabled={disabled}
          aria-disabled={disabled}
          onChange={(e: TextChangeEvent) => setQuery(e.value)}
        />
      )}
      <View className="xfl-columns">
        <View className="xfl-col">
          <Text className="xfl-col-head">{availableLabel}</Text>
          <View
            role="listbox"
            aria-label={availableLabel}
            focusGroup="vertical"
            typeahead
            className="xfl-list"
          >
            {items.map((item, i) => (
              <TransferListRow
                key={item}
                label={item}
                direction="add"
                actionLabel="+"
                actionIcon={addIcon}
                disabled={disabled || length(disabledItems.filter((d) => d === i + 1)) > 0}
                hidden={chosen.includes(item) || !item.toLowerCase().includes(query.toLowerCase())}
                onMove={() => {
                  if (!(disabled || length(disabledItems.filter((d) => d === i + 1)) > 0)) {
                    setChosen([...chosen, item]);
                    onChange(i + 1);
                  }
                }}
              />
            ))}
          </View>
        </View>
        <View className="xfl-actions">
          <View
            role="button"
            tabIndex={0}
            aria-label={"Add all to " + selectedLabel}
            aria-disabled={disabled}
            className="xfl-bulk"
            onClick={() => {
              if (!disabled) {
                setChosen(
                  new Set(
                    items.filter((v) =>
                      chosen.includes(v) ||
                        !(
                          length(
                            disabledItems.filter((d) =>
                              d >= 1 && d <= length(items) && items[d - 1] === v)
                          ) > 0
                        ))
                  )
                );
                onChange(0);
              }
            }}
          >
            {addIcon === "" && <Text aria-hidden={true}>{">>"}</Text>}
            {addIcon !== "" && <Icon name={addIcon} size="sm" />}
          </View>
          <View
            role="button"
            tabIndex={0}
            aria-label={"Remove all from " + selectedLabel}
            aria-disabled={disabled}
            className="xfl-bulk"
            onClick={() => {
              if (!disabled) {
                setChosen(
                  chosen.filter((v) =>
                    length(
                      disabledItems.filter((d) =>
                        d >= 1 && d <= length(items) && items[d - 1] === v)
                    ) > 0)
                );
                onChange(0);
              }
            }}
          >
            {removeIcon === "" && <Text aria-hidden={true}>{"<<"}</Text>}
            {removeIcon !== "" && <Icon name={removeIcon} size="sm" />}
          </View>
        </View>
        <View className="xfl-col">
          <Text className="xfl-col-head">{selectedLabel}</Text>
          <View
            role="listbox"
            aria-label={selectedLabel}
            focusGroup="vertical"
            typeahead
            className="xfl-list"
          >
            {chosen.map((item, i) => (
              <TransferListRow
                key={item}
                label={item}
                direction="remove"
                actionLabel="-"
                actionIcon={removeIcon}
                moveUpIcon={moveUpIcon}
                moveDownIcon={moveDownIcon}
                disabled={disabled ||
                  length(
                    disabledItems.filter((d) =>
                      d >= 1 && d <= length(items) && items[d - 1] === item)
                  ) > 0}
                hidden={!item.toLowerCase().includes(query.toLowerCase())}
                reorderable={query === ""}
                first={i === 0 ||
                  length(
                    disabledItems.filter((d) =>
                      d >= 1 && d <= length(items) && items[d - 1] === chosen[i - 1])
                  ) > 0}
                last={i + 1 === chosen.length ||
                  length(
                    disabledItems.filter((d) =>
                      d >= 1 && d <= length(items) && items[d - 1] === chosen[i + 1])
                  ) > 0}
                onMoveUp={() => {
                  if (
                    !(
                      disabled ||
                        length(
                          disabledItems.filter((d) =>
                            d >= 1 && d <= length(items) && items[d - 1] === item)
                        ) > 0 ||
                        i === 0 ||
                        length(
                          disabledItems.filter((d) =>
                            d >= 1 && d <= length(items) && items[d - 1] === chosen[i - 1])
                        ) > 0
                    )
                  ) {
                    setChosen([
                      ...chosen.slice(0, i - 1),
                      item,
                      chosen[i - 1],
                      ...chosen.slice(i + 1),
                    ]);
                    onChange(i);
                  }
                }}
                onMoveDown={() => {
                  if (
                    !(
                      disabled ||
                        length(
                          disabledItems.filter((d) =>
                            d >= 1 && d <= length(items) && items[d - 1] === item)
                        ) > 0 ||
                        i + 1 === chosen.length ||
                        length(
                          disabledItems.filter((d) =>
                            d >= 1 && d <= length(items) && items[d - 1] === chosen[i + 1])
                        ) > 0
                    )
                  ) {
                    setChosen([...chosen.slice(0, i), chosen[i + 1], item, ...chosen.slice(i + 2)]);
                    onChange(i + 2);
                  }
                }}
                onMove={() => {
                  if (
                    !(
                      disabled ||
                        length(
                          disabledItems.filter((d) =>
                            d >= 1 && d <= length(items) && items[d - 1] === item)
                        ) > 0
                    )
                  ) {
                    setChosen(chosen.filter((v) => v !== item));
                    onChange(i + 1);
                  }
                }}
              />
            ))}
          </View>
        </View>
      </View>
      <Text aria-live="polite" className="xfl-status">
        {`${chosen.length} of ${length(items)} selected`}
      </Text>
      {footer && (
        <View className="xfl-footer">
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
              if (!controlled) {
                setOwnApplied(chosen);
              }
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

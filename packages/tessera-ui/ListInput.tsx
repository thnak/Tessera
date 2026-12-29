// SPDX-License-Identifier: MIT

// `ListInput`, the editable list of records of the Instrument library (docs/specs/components/
// ListInput.md, ADR-064 tier 3; the Astryx `lab` role): a label and description, one `ListInputRow`
// per record (a text field with reorder and remove actions), an empty state, an Add action and a
// validation message. It is controlled, because the records are the caller's data: `items` is the
// list of current field texts and every action is a callback the caller applies to its own list.
// `onEdit(index)`, `onRemove(index)`, `onMoveUp(index)` and `onMoveDown(index)` take the 1-based
// position of the row, `onAdd` takes none. A callback has one parameter, so the edited text comes
// separately: `onItemFocus(index)` names the row the user entered and `onItemText(text)` carries
// the new text of that row. Focus is its own event, so the index is committed before any typing.
//
// V1 records have one text field each; multi-field records (and the first-record field labels) need
// a record-typed list, and pointer drag-to-reorder needs drag events, both in the spec's section 9.
// `min` and `max` bound the list: the Add action is disabled at `max`, and a row's remove is not
// offered below `min` by the caller (the component only reports). A non-empty `error` is rendered
// as text below the list. Parts: `tlinp`, `tlinp-label`, `tlinp-description`, `tlinp-rows`,
// `tlinp-empty`, `tlinp-add`, `tlinp-error` from `list-input.css` (row parts: ListInputRow.tsx).
//
// Accessibility: a `group` named `label` holding the rows; the empty state is a `status` text; Add is
// a `button` named `addLabel` (`aria-disabled` at `max`); the error is visible text, not color alone.

import { length } from "tessera";
import { ListInputRow } from "./ListInputRow";

export type ListInputProps = {
  label: string;
  description?: string;
  items?: string[];
  itemLabel?: string;
  addLabel?: string;
  emptyText?: string;
  error?: string;
  max?: int;
  disabled?: boolean;
  onAdd?: () => void;
  onEdit?: (index: int) => void;
  onItemFocus?: (index: int) => void;
  onItemText?: (text: string) => void;
  onRemove?: (index: int) => void;
  onMoveUp?: (index: int) => void;
  onMoveDown?: (index: int) => void;
};

export function ListInput({
  label,
  description = "",
  items = [],
  itemLabel = "Item",
  addLabel = "Add item",
  emptyText = "No items yet",
  error = "",
  max = 0,
  disabled = false,
  onAdd,
  onEdit,
  onItemFocus,
  onItemText,
  onRemove,
  onMoveUp,
  onMoveDown,
}: ListInputProps) {
  return (
    <View
      role="group"
      aria-label={label}
      className={`tlinp ${error !== "" ? "tlinp-invalid" : "tlinp-valid"} ${disabled ? "tlinp-disabled" : "tlinp-enabled"}`}
    >
      <Text part="field-label" className="tlinp-label">{label}</Text>
      {description !== "" && (
        <Text part="field-status" className="tlinp-description">{description}</Text>
      )}
      <View windowing="off" className="tlinp-rows">
        {items.map((item, i) => (
          <ListInputRow
            key={i}
            label={`${itemLabel} ${i + 1}`}
            value={item}
            first={i === 0}
            last={i + 1 === length(items)}
            disabled={disabled}
            onFocus={() => onItemFocus(i + 1)}
            onEdit={(text: string) => {
              onEdit(i + 1);
              onItemText(text);
            }}
            onRemove={() => onRemove(i + 1)}
            onMoveUp={() => onMoveUp(i + 1)}
            onMoveDown={() => onMoveDown(i + 1)}
          />
        ))}
        {length(items) === 0 && <Text role="status" className="tlinp-empty">{emptyText}</Text>}
      </View>
      <View
        role="button"
        tabIndex={0}
        aria-label={addLabel}
        aria-disabled={disabled || (max > 0 && length(items) >= max)}
        className={`tlinp-add ${disabled || (max > 0 && length(items) >= max) ? "tlinp-add-off" : "tlinp-add-on"}`}
        onClick={() => !disabled && (max === 0 || length(items) < max) && onAdd()}
      >
        <Text>{addLabel}</Text>
      </View>
      {error !== "" && <Text part="field-status" className="tlinp-error">{error}</Text>}
    </View>
  );
}

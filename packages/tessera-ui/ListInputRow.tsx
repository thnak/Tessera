// SPDX-License-Identifier: MIT

// `ListInputRow`, one record row of a `ListInput` (ListInput.tsx, docs/specs/components/
// ListInput.md): a text field, a pair of reorder buttons and a remove button. Presentational: the
// owner passes the value and one payload-free callback per action, so the owner's `.map` can bind
// each to the row's index (the subset allows that on a component's callback prop).
//
// The text lives in the owner's data, not here: an edit calls `onEdit(value)` with the new text, and
// `onFocus` tells the owner which row the user is in. The reorder
// control is a pair of buttons ("Move up", "Move down") rather than a drag handle, so reordering works
// from the keyboard, a screen reader and a pointer alike; the first row's up and the last row's down
// are disabled. Parts: `tlinp-row`, `tlinp-field`, `tlinp-action` from `list-input.css`.
//
// Accessibility: the field is a `textbox` named `label` ("Item 2"); each action is a `button` named
// "<action> <label>" with `aria-disabled`; a disabled row calls nothing.

import { TextChangeEvent } from "tessera";

export type ListInputRowProps = {
  label: string;
  value: string;
  first?: boolean;
  last?: boolean;
  removeLabel?: string;
  moveUpLabel?: string;
  moveDownLabel?: string;
  disabled?: boolean;
  onEdit?: (value: string) => void;
  onFocus?: () => void;
  onRemove?: () => void;
  onMoveUp?: () => void;
  onMoveDown?: () => void;
};

export function ListInputRow({
  label,
  value,
  first = false,
  last = false,
  removeLabel = "Remove",
  moveUpLabel = "Move up",
  moveDownLabel = "Move down",
  disabled = false,
  onEdit,
  onFocus,
  onRemove,
  onMoveUp,
  onMoveDown,
}: ListInputRowProps) {
  return (
    <View
      className={`tlinp-row ${disabled ? "tlinp-row-disabled" : "tlinp-row-enabled"}`}
      onFocus={() => onFocus()}
    >
      <View
        role="button"
        tabIndex={0}
        aria-label={`${moveUpLabel} ${label}`}
        aria-disabled={disabled || first}
        className={`tlinp-action ${disabled || first ? "tlinp-action-off" : "tlinp-action-on"}`}
        onClick={() => !disabled && !first && onMoveUp()}
      >
        <Text aria-hidden={true}>↑</Text>
      </View>
      <View
        role="button"
        tabIndex={0}
        aria-label={`${moveDownLabel} ${label}`}
        aria-disabled={disabled || last}
        className={`tlinp-action ${disabled || last ? "tlinp-action-off" : "tlinp-action-on"}`}
        onClick={() => !disabled && !last && onMoveDown()}
      >
        <Text aria-hidden={true}>↓</Text>
      </View>
      <TextInput
        className="tlinp-field"
        aria-label={label}
        // `defaultValue`, not `value`: a caller that ignores the text must not undo the edit. A
        // changed `value` still replaces the text.
        defaultValue={value}
        disabled={disabled}
        aria-disabled={disabled}
        onChange={(e: TextChangeEvent) => onEdit(e.value)}
      />
      <View
        role="button"
        tabIndex={0}
        aria-label={`${removeLabel} ${label}`}
        aria-disabled={disabled}
        className="tlinp-action tlinp-action-on"
        onClick={() => !disabled && onRemove()}
      >
        <Text aria-hidden={true}>×</Text>
      </View>
    </View>
  );
}

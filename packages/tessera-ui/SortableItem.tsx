// SPDX-License-Identifier: MIT

// `SortableItem`, one row of a `Sortable` (Sortable.tsx, docs/specs/components/Sortable.md). The row
// is both the drag source and a drop target of the list's group, so a row dropped on it takes its
// place. Its move buttons are ordinary buttons inside the row: Space on a focused button presses it
// and does not lift the row, which only the focused row itself does.
//
// Accessibility: a focusable `listitem` named `label`; the buttons are named "Move up <label>" and
// "Move down <label>", with `aria-disabled` at the ends of the list. Parts: `tsrt-item`,
// `tsrt-grip`, `tsrt-label`, `tsrt-move` from `sortable.css`.

import { useRef, useDraggable, useDropTarget } from "tessera";

export type SortableItemProps = {
  id: string;
  label: string;
  group: string;
  first?: boolean;
  last?: boolean;
  moveButtons?: boolean;
  disabled?: boolean;
  onDrop?: (source: string) => void;
  onUp?: () => void;
  onDown?: () => void;
};

export function SortableItem({
  id,
  label,
  group,
  first = false,
  last = false,
  moveButtons = true,
  disabled = false,
  onDrop,
  onUp,
  onDown,
}: SortableItemProps) {
  const row = useRef<View>(null);
  const drag = useDraggable(row, { id: id, group: group, disabled: disabled });
  const drop = useDropTarget(row, {
    group: group,
    disabled: disabled,
    onDrop: (source) => onDrop(source),
  });

  return (
    <View
      ref={row}
      role="listitem"
      aria-label={label}
      aria-disabled={disabled}
      className={`tsrt-item ${drop.over ? "tsrt-over" : "tsrt-rest"} ${drag.dragging ? "tsrt-drag" : "tsrt-still"}`}
    >
      <Text aria-hidden={true} className="tsrt-grip">::</Text>
      <Text className="tsrt-label">{label}</Text>
      {moveButtons && (
        <View
          role="button"
          tabIndex={0}
          aria-label={"Move up " + label}
          aria-disabled={disabled || first}
          className={`tsrt-move ${disabled || first ? "tsrt-move-off" : "tsrt-move-on"}`}
          onClick={() => !disabled && !first && onUp()}
        >
          <Text aria-hidden={true}>↑</Text>
        </View>
      )}
      {moveButtons && (
        <View
          role="button"
          tabIndex={0}
          aria-label={"Move down " + label}
          aria-disabled={disabled || last}
          className={`tsrt-move ${disabled || last ? "tsrt-move-off" : "tsrt-move-on"}`}
          onClick={() => !disabled && !last && onDown()}
        >
          <Text aria-hidden={true}>↓</Text>
        </View>
      )}
    </View>
  );
}

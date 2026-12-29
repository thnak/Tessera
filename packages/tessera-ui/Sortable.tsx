// SPDX-License-Identifier: MIT

// `Sortable`, the reorderable list of the Instrument library (docs/specs/components/Sortable.md): a
// `list` of rows that are dragged to a new place, on the engine's drag and drop (ADR-091,
// drag-and-drop-v1.md). It is controlled: `items` is the caller's order and `onMove(fromIndex, toIndex)` asks
// the caller to move the row at 1-based position `fromIndex` to position `toIndex`. Every row has an `id`,
// unique within the list, and a visible `label`.
//
// Ways to move a row: drag it with a mouse or pen (8 px), a long press by touch; from the keyboard
// focus it, press Space, step through the places with the arrows and press Space or Enter (Escape
// cancels); or press its "Move up" and "Move down" buttons, which also serve a single pointer that
// cannot drag (`moveButtons={false}` hides them). A move is read out by a polite live region.
// `group` names the drag group (the default is the label), so two lists never exchange rows.
// Parts: `tsrt`, `tsrt-hint`, `tsrt-list`, `tsrt-empty` from `sortable.css`; rows are
// `SortableItem`'s (`tsrt-item*`).

import { length, useState } from "tessera";
import { SortableItem } from "./SortableItem";
import { VisuallyHidden } from "./VisuallyHidden";

export type SortableItemRec = { id: string; label: string };

export type SortableProps = {
  label: string;
  items?: SortableItemRec[];
  group?: string;
  emptyText?: string;
  moveButtons?: boolean;
  disabled?: boolean;
  onMove?: (fromIndex: int, toIndex: int) => void;
};

export function Sortable({
  label,
  items = [],
  group = "",
  emptyText = "No items yet",
  moveButtons = true,
  disabled = false,
  onMove,
}: SortableProps) {
  const [status, setStatus] = useState<string>("");
  return (
    <View
      role="group"
      aria-label={label}
      className={`tsrt ${disabled ? "tsrt-disabled" : "tsrt-enabled"}`}
    >
      <VisuallyHidden>
        <Text className="tsrt-hint">
          Press Space to pick up a row, the arrow keys to move it and Space to drop it.
        </Text>
      </VisuallyHidden>
      <View role="list" aria-label={label} windowing="off" className="tsrt-list">
        {items.map((item, i) => (
          <SortableItem
            key={item.id}
            id={item.id}
            label={item.label}
            group={group !== "" ? group : "sortable:" + label}
            first={i === 0}
            last={i + 1 === length(items)}
            moveButtons={moveButtons}
            disabled={disabled}
            onDrop={(source: string) => {
              const origin = items.findIndex((other) => other.id === source) + 1;
              if (origin > 0 && origin !== i + 1) {
                setStatus(
                  "Moved " + items.reduce(
                    (all, other) => (other.id === source ? other.label : all),
                    ""
                  ) + ` to position ${i + 1} of ${length(items)}`
                );
                onMove(origin, i + 1);
              }
            }}
            onUp={() => {
              setStatus("Moved " + item.label + ` to position ${i} of ${length(items)}`);
              onMove(i + 1, i);
            }}
            onDown={() => {
              setStatus("Moved " + item.label + ` to position ${i + 2} of ${length(items)}`);
              onMove(i + 1, i + 2);
            }}
          />
        ))}
        {length(items) === 0 && <Text role="status" className="tsrt-empty">{emptyText}</Text>}
      </View>
      <VisuallyHidden>
        <Text aria-live="polite" className="tsrt-status">{status}</Text>
      </VisuallyHidden>
    </View>
  );
}

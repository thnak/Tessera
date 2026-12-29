// SPDX-License-Identifier: MIT

// `KanbanCard`, one card of a `Kanban` (Kanban.tsx, docs/specs/components/Kanban.md). The card is the
// drag source and a drop target, so a card dropped on it takes its place. `focusMe` focuses it when it
// appears or becomes the moved card, so a move to another column does not lose the keyboard. The
// move buttons are ordinary buttons inside the card: Space on a focused button presses it and does
// not lift the card.
//
// Accessibility: a focusable `listitem` named `title`; the buttons are named "Move <title> to
// previous column", "... next column", "Move <title> up" and "... down", with `aria-disabled` where
// there is nowhere to go. Parts: `tkb-card`, `tkb-title`, `tkb-moves`, `tkb-move` from `kanban.css`.

import { useDraggable, useDropTarget, useEffect, useElementSize, useRef, useState } from "tessera";

// One card of a board: `column` names the column it stands in.
export type KanbanCardRec = { id: string; title: string; column: string };

export type KanbanCardProps = {
  id: string;
  title: string;
  group: string;
  first?: boolean;
  last?: boolean;
  left?: boolean;
  right?: boolean;
  focusMe?: boolean;
  moveButtons?: boolean;
  disabled?: boolean;
  onDrop?: (source: string) => void;
  onUp?: () => void;
  onDown?: () => void;
  onLeft?: () => void;
  onRight?: () => void;
};

export function KanbanCard({
  id,
  title,
  group,
  first = false,
  last = false,
  left = false,
  right = false,
  focusMe = false,
  moveButtons = true,
  disabled = false,
  onDrop,
  onUp,
  onDown,
  onLeft,
  onRight,
}: KanbanCardProps) {
  const card = useRef<View>(null);
  const drag = useDraggable(card, { id: id, group: group, disabled: disabled });
  const drop = useDropTarget(card, {
    group: group,
    disabled: disabled,
    onDrop: (source) => onDrop(source),
  });
  // A card moved to another column is a new node. It takes the focus once it has been laid out, which
  // is when the node is in the tree and can hold it, and only once.
  const size = useElementSize(card);
  const [taken, setTaken] = useState<boolean>(false);
  useEffect(() => {
    if (focusMe && !taken && size.width > 0) {
      card.focus();
      setTaken(true);
    }
  }, [focusMe, taken, size.width]);

  return (
    <View
      ref={card}
      role="listitem"
      aria-label={title}
      aria-disabled={disabled}
      className={`tkb-card ${drop.over ? "tkb-over" : "tkb-rest"} ${drag.dragging ? "tkb-drag" : "tkb-still"}`}
    >
      <Text className="tkb-title">{title}</Text>
      {moveButtons && (
        <View className="tkb-moves">
          <View
            role="button"
            tabIndex={0}
            aria-label={"Move " + title + " to previous column"}
            aria-disabled={disabled || !left}
            className={`tkb-move ${disabled || !left ? "tkb-move-off" : "tkb-move-on"}`}
            onClick={() => !disabled && left && onLeft()}
          >
            <Text aria-hidden={true} className="tkb-side">‹</Text>
          </View>
          <View
            role="button"
            tabIndex={0}
            aria-label={"Move " + title + " up"}
            aria-disabled={disabled || first}
            className={`tkb-move ${disabled || first ? "tkb-move-off" : "tkb-move-on"}`}
            onClick={() => !disabled && !first && onUp()}
          >
            <Text aria-hidden={true}>↑</Text>
          </View>
          <View
            role="button"
            tabIndex={0}
            aria-label={"Move " + title + " down"}
            aria-disabled={disabled || last}
            className={`tkb-move ${disabled || last ? "tkb-move-off" : "tkb-move-on"}`}
            onClick={() => !disabled && !last && onDown()}
          >
            <Text aria-hidden={true}>↓</Text>
          </View>
          <View
            role="button"
            tabIndex={0}
            aria-label={"Move " + title + " to next column"}
            aria-disabled={disabled || !right}
            className={`tkb-move ${disabled || !right ? "tkb-move-off" : "tkb-move-on"}`}
            onClick={() => !disabled && right && onRight()}
          >
            <Text aria-hidden={true} className="tkb-side">›</Text>
          </View>
        </View>
      )}
    </View>
  );
}

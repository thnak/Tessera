// SPDX-License-Identifier: MIT

// `Kanban`, a board of columns of cards in the Instrument library (docs/specs/components/Kanban.md),
// on the engine's drag and drop (ADR-091, drag-and-drop-v1.md). It is controlled: `columns` and
// `cards` are the caller's data (a card names its column, and its order within a column is the order
// of `cards`), and `onMove(card, column, before)` asks the caller to move the card with id `card`
// into `column`, in front of the card with id `before`, or at the end when `before` is empty. Ids are
// unique on the board.
//
// Ways to move a card: drag it (8 px by mouse or pen, long press by touch) onto a card, which gives
// it that place, or onto the end of a column; from the keyboard focus it, press Space, step through
// the places with the arrows and press Space or Enter (Escape cancels); or press its four move
// buttons (previous and next column, up and down), which also serve a single pointer that cannot
// drag (`moveButtons={false}` hides them). A card moved to another column keeps the focus there, and
// every move is read out by a polite live region.
// Parts: `tkb`, `tkb-columns` from `kanban.css`; columns are `KanbanColumn`'s, cards
// `KanbanCard`'s.

import { useState } from "tessera";
import type { KanbanCardRec } from "./KanbanCard";
import { KanbanColumn } from "./KanbanColumn";
import { VisuallyHidden } from "./VisuallyHidden";

export type KanbanColumnRec = { id: string; title: string };

export type KanbanProps = {
  label: string;
  columns?: KanbanColumnRec[];
  cards?: KanbanCardRec[];
  moveButtons?: boolean;
  disabled?: boolean;
  onMove?: (card: string, column: string, before: string) => void;
};

export function Kanban({
  label,
  columns = [],
  cards = [],
  moveButtons = true,
  disabled = false,
  onMove,
}: KanbanProps) {
  const [moved, setMoved] = useState<string>("");
  const [status, setStatus] = useState<string>("");
  return (
    <View
      role="group"
      aria-label={label}
      className={`tkb ${disabled ? "tkb-disabled" : "tkb-enabled"}`}
    >
      <VisuallyHidden>
        <Text className="tkb-hint">
          Press Space to pick up a card, the arrow keys to move it and Space to drop it.
        </Text>
      </VisuallyHidden>
      <View windowing="off" className="tkb-columns">
        {columns.map((column, k) => (
          <KanbanColumn
            key={column.id}
            column={column.id}
            title={column.title}
            cards={cards.filter((card) => card.column === column.id)}
            group={"kanban:" + label}
            previous={columns[k - 1]?.id ?? ""}
            next={columns[k + 1]?.id ?? ""}
            focused={moved}
            moveButtons={moveButtons}
            disabled={disabled}
            onMove={(card: string, target: string, before: string) => {
              setMoved(card);
              setStatus(
                "Moved " + cards.reduce(
                  (all, other) => (other.id === card ? other.title : all),
                  ""
                ) + " to " + columns.reduce(
                  (all, other) => (other.id === target ? other.title : all),
                  ""
                )
              );
              onMove(card, target, before);
            }}
          />
        ))}
      </View>
      <VisuallyHidden>
        <Text aria-live="polite" className="tkb-status">{status}</Text>
      </VisuallyHidden>
    </View>
  );
}

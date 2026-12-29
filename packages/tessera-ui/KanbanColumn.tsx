// SPDX-License-Identifier: MIT

// `KanbanColumn`, one column of a `Kanban` (Kanban.tsx, docs/specs/components/Kanban.md): a header
// with the title and card count, the cards, and an end zone that takes a card to the bottom of the
// column (and is the whole drop area of an empty one). The end zone, not the column, is the drop
// target, so the keyboard visits the places in reading order.
//
// Accessibility: a `list` named `title`; the end zone is named "End of <title>" in the drag
// announcements. Parts: `tkb-col`, `tkb-col-head`, `tkb-cards`, `tkb-end`, `tkb-empty` from
// `kanban.css`.

import { length, useRef, useDropTarget } from "tessera";
import type { KanbanCardRec } from "./KanbanCard";
import { KanbanCard } from "./KanbanCard";

export type KanbanColumnProps = {
  column: string;
  title: string;
  group: string;
  cards?: KanbanCardRec[];
  previous?: string;
  next?: string;
  focused?: string;
  moveButtons?: boolean;
  disabled?: boolean;
  onMove?: (card: string, column: string, before: string) => void;
};

export function KanbanColumn({
  column,
  title,
  group,
  cards = [],
  previous = "",
  next = "",
  focused = "",
  moveButtons = true,
  disabled = false,
  onMove,
}: KanbanColumnProps) {
  const end = useRef<View>(null);
  const drop = useDropTarget(end, {
    group: group,
    disabled: disabled,
    onDrop: (source) => onMove(source, column, ""),
  });

  return (
    <View className="tkb-col">
      <Text className="tkb-col-head">{`${title} (${length(cards)})`}</Text>
      <View role="list" aria-label={title} windowing="off" className="tkb-cards">
        {cards.map((card, i) => (
          <KanbanCard
            key={card.id}
            id={card.id}
            title={card.title}
            group={group}
            first={i === 0}
            last={i + 1 === length(cards)}
            left={previous !== ""}
            right={next !== ""}
            focusMe={focused === card.id}
            moveButtons={moveButtons}
            disabled={disabled}
            onDrop={(source: string) => {
              const origin = cards.findIndex((other) => other.id === source);
              if (origin >= 0 && origin < i) {
                onMove(source, column, cards[i + 1]?.id ?? "");
              } else {
                onMove(source, column, card.id);
              }
            }}
            onUp={() => onMove(card.id, column, cards[i - 1]?.id ?? "")}
            onDown={() => onMove(card.id, column, cards[i + 2]?.id ?? "")}
            onLeft={() => onMove(card.id, previous, "")}
            onRight={() => onMove(card.id, next, "")}
          />
        ))}
      </View>
      <View
        ref={end}
        aria-label={"End of " + title}
        className={`tkb-end ${drop.over ? "tkb-over" : "tkb-rest"}`}
      >
        {length(cards) === 0 && <Text className="tkb-empty">No cards</Text>}
      </View>
    </View>
  );
}

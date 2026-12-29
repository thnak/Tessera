// SPDX-License-Identifier: MIT

// The Sortable and Kanban gallery page (`--page sortable`): both components are controlled, so the
// page owns the order and applies each `onMove`, with the update the specs show
// (docs/specs/components/Sortable.md, Kanban.md). The status lines echo the last request for
// `gallery_sortable_runtime`, which drives the page by pointer and keyboard.

import { useState } from "tessera";
import { Kanban } from "./Kanban";
import { KanbanCardRec } from "./KanbanCard";
import { Sortable, SortableItemRec } from "./Sortable";

export function SortablePage() {
  const [tasks, setTasks] = useState<SortableItemRec[]>([
    { id: "plan", label: "Plan the release" },
    { id: "build", label: "Build the installer" },
    { id: "test", label: "Run the tests" },
    { id: "ship", label: "Ship it" },
  ]);
  const [cards, setCards] = useState<KanbanCardRec[]>([
    { id: "a", title: "Write docs", column: "todo" },
    { id: "b", title: "Fix login", column: "todo" },
    { id: "c", title: "Add search", column: "doing" },
  ]);
  const [last, setLast] = useState<string>("none");

  return (
    <View className="g-page">
      <Text className="g-title">Sortable</Text>
      <Sortable
        label="Release steps"
        items={tasks}
        onMove={(fromIndex: int, toIndex: int) => {
          const moved = tasks.slice(fromIndex - 1, fromIndex);
          const rest = [...tasks.slice(0, fromIndex - 1), ...tasks.slice(fromIndex)];
          setTasks([...rest.slice(0, toIndex - 1), ...moved, ...rest.slice(toIndex - 1)]);
          setLast(`row ${fromIndex} to ${toIndex}`);
        }}
      />
      <Sortable
        label="Locked steps"
        disabled
        items={[{ id: "sign", label: "Sign the build" }, { id: "tag", label: "Tag the commit" }]}
      />
      <Sortable label="Empty list" />
      <Text className="g-title">Kanban</Text>
      <Kanban
        label="Sprint"
        columns={[
          { id: "todo", title: "To do" },
          { id: "doing", title: "Doing" },
          { id: "done", title: "Done" },
        ]}
        cards={cards}
        onMove={(card: string, column: string, before: string) => {
          const title = cards.reduce((all, other) => (other.id === card ? other.title : all), "");
          const rest = cards.filter((other) => other.id !== card);
          const at = before === "" ? rest.length : rest.findIndex((other) => other.id === before);
          setCards([
            ...rest.slice(0, at),
            { id: card, title: title, column: column },
            ...rest.slice(at),
          ]);
          setLast(card + " to " + column + " before " + before);
        }}
      />
      <Text className="g-note">{"Last move: " + last}</Text>
    </View>
  );
}

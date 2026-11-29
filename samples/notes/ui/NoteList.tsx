// SPDX-License-Identifier: MIT
//
// The list route: search field, New button and the notes in a VirtualList. The list is the C++
// NotesService's `items` observable (a `list<Note>`, ui/services.json). The search text goes to the
// service (`search`, through a native handler: a service call cannot take an event payload) and to
// the store, which remembers it across launches.
//
// A row is a NoteRow component (ui/NoteRow.tsx), so the pointer opens a note: its `onOpen` callback
// gets the row's id. The keyboard works too: Up and Down move the selection (the `marker`), Enter
// opens it, and the Open button does the same (the chords are declared below).

import { TextChangeEvent, useHotkeys, useService, useObservable } from "tessera";
import { Note } from "./note";
import { useTranslation } from "react-i18next";
import { Button } from "tessera-ui/Button";
import { NoteRow } from "./NoteRow";
import { useNotesUi } from "./store";

export function NoteList() {
  const { t } = useTranslation();
  const notes = useService<NotesService>();
  const items = useObservable(notes.items);
  const count = useObservable(notes.count);
  const down = useHotkeys({
    chords: "arrowdown",
    allowInTextInput: true,
    onTrigger: () => notes.move(1),
  });
  const up = useHotkeys({
    chords: "arrowup",
    allowInTextInput: true,
    onTrigger: () => notes.move(-1),
  });
  const enter = useHotkeys({ chords: "enter", onTrigger: () => notes.open_selected() });
  const query = useNotesUi((s) => s.query);
  // Note: bind::search_changed
  const onSearch = (e: TextChangeEvent): void => {};
  return (
    <View className="list-page">
      <View className="tools">
        <TextInput
          className="search"
          aria-label={t("list.search")}
          placeholder={t("list.search")}
          value={query}
          onChange={onSearch}
        />
        <Button label={t("list.open")} onPress={() => notes.open_selected()}>
          <Text>{t("list.open")}</Text>
        </Button>
        <Button label={t("list.new")} variant="primary" onPress={() => notes.open(0)}>
          <Text>{t("list.new")}</Text>
        </Button>
      </View>
      {count === 0 && <Text className="empty">{t("list.empty")}</Text>}
      <VirtualList className="rows" itemSize={56} gap={6}>
        {items.map((n) => (
          <NoteRow
            key={n.id}
            noteId={n.id}
            title={n.title}
            updated={n.updated}
            marker={n.marker}
            onOpen={(id: int) => notes.open(id)}
          />
        ))}
      </VirtualList>
    </View>
  );
}

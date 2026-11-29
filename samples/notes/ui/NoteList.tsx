// SPDX-License-Identifier: MIT
//
// The list route: search field, New button and the notes in a VirtualList. The list is the C++
// NotesService's `items` observable (a `list<Note>`, ui/services.json). The search text goes to the
// service (`search`, through a native handler: a service call cannot take an event payload) and to
// the store, which remembers it across launches.
//
// A virtual item template cannot hold a component or a handler that reads the item (both are
// deferred in codegen), so a row cannot be clicked. The list is driven from the keyboard instead:
// Up and Down move the selection (the `marker`), Enter opens it, and the Open button does the same
// (the chords are declared on the root, ui/App.tsx).

import { TextChangeEvent, useService, useObservable } from "tessera";
import { Note } from "./note";
import { useTranslation } from "react-i18next";
import { Button } from "tessera-ui/Button";
import { useNotesUi } from "./store";

export function NoteList() {
  const { t } = useTranslation();
  const notes = useService<NotesService>();
  const items = useObservable(notes.items);
  const count = useObservable(notes.count);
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
          <View key={n.id} className="row" role="listitem">
            <Text className="row-mark">{n.marker}</Text>
            <Text className="row-title">{n.title}</Text>
            <Text className="row-meta">{n.updated}</Text>
          </View>
        ))}
      </VirtualList>
    </View>
  );
}

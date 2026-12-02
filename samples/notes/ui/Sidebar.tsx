// SPDX-License-Identifier: MIT
//
// The sidebar: "All notes", the notebooks (nested ones indented), a field to add a notebook, the
// tags (a click filters the list by that tag, a second click clears it) and the Trash link. The rows
// are `SideRow` instances of eager lists: each row's handler captures its loop index and the service
// maps it back to a notebook or a tag.

import { TextChangeEvent, useService, useObservable } from "tessera";
import { NavLink } from "react-router-dom";
import { useTranslation } from "react-i18next";
import { Button } from "tessera-ui/Button";
import { Folder, TagItem, Info } from "./note";
import { SideRow } from "./SideRow";

export function Sidebar() {
  const { t } = useTranslation();
  const notes = useService<NotesService>();
  const info = useObservable(notes.info);
  const folders = useObservable(notes.folders);
  const tags = useObservable(notes.tags);
  // Note: bind::name_changed
  const onName = (e: TextChangeEvent): void => {};
  return (
    <View className="sidebar" role="navigation" aria-label={t("side.label")}>
      <Text className="side-title">{t("side.notebooks")}</Text>
      <SideRow
        text={t("side.all")}
        total={info.total}
        depth={0}
        active={info.view === "notebook" && info.notebook === 0}
        onPick={() => notes.show_all()}
      />
      {folders.map((f, i) => (
        <SideRow
          key={f.id}
          text={f.name}
          total={f.count}
          depth={f.depth}
          active={f.active}
          onPick={() => notes.open_notebook(i)}
        />
      ))}
      <View className="side-add">
        <TextInput
          className="side-input"
          aria-label={t("side.new")}
          placeholder={t("side.new")}
          value={info.new_name}
          onChange={onName}
        />
        <Button
          label={t("side.add")}
          size="sm"
          variant="secondary"
          onPress={() => notes.add_notebook()}
        >
          <Text>+</Text>
        </Button>
      </View>
      {info.can_delete_notebook && (
        <View className="side-delete">
          <Button
            label={t("side.delete")}
            size="sm"
            variant="ghost"
            onPress={() => notes.ask("delete_notebook")}
          >
            <Text>{t("side.delete")}</Text>
          </Button>
        </View>
      )}
      <NavLink to="/trash" className="side-link">{t("side.trash")}</NavLink>
      <Text className="side-title">{t("side.tags")}</Text>
      {info.tag_count === 0 && <Text className="muted">{t("side.no_tags")}</Text>}
      {tags.map((g, i) => (
        <SideRow
          key={g.name}
          text={g.name}
          total={g.count}
          depth={0}
          active={g.active}
          onPick={() => notes.toggle_tag(i)}
        />
      ))}
    </View>
  );
}

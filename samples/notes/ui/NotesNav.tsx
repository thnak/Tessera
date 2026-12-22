// SPDX-License-Identifier: MIT
//
// The navigation pane: "All notes", the notebooks (nested ones indented), a field to add a notebook,
// the Trash link and the tags (a click filters the list by that tag, a second click clears it). It is
// the library `Sidebar` with `SidebarGroup`s and `SidebarItem`s, filled from NotesService; the
// `sidebar` box around it is the layout pane (width, scrolling, hidden in a narrow window) and scopes
// the app's own look (app.css). The items are rows of eager lists: each handler captures its loop index
// and the service maps it back to a notebook or a tag.

import { TextChangeEvent, useService, useObservable } from "tessera";
import { NavLink } from "react-router-dom";
import { useTranslation } from "react-i18next";
import { Button } from "tessera-ui/Button";
import { Sidebar } from "tessera-ui/Sidebar";
import { SidebarGroup } from "tessera-ui/SidebarGroup";
import { SidebarItem } from "tessera-ui/SidebarItem";
import { Folder, TagItem, Info } from "./note";

export function NotesNav() {
  const { t } = useTranslation();
  const notes = useService<NotesService>();
  const info = useObservable(notes.info);
  const total = useObservable(notes.total);
  const folders = useObservable(notes.folders);
  const tags = useObservable(notes.tags);
  // Note: bind::name_changed
  const onName = (e: TextChangeEvent): void => {};
  return (
    <View className="sidebar">
      <Sidebar label={t("side.label")}>
        <SidebarGroup label={t("side.notebooks")}>
          <SidebarItem
            label={t("side.all")}
            count={`${total}`}
            selected={info.view === "notebook" && info.notebook === 0}
            onSelect={() => notes.show_all()}
          />
          {folders.map((f, i) => (
            <SidebarItem
              key={f.id}
              label={f.name}
              count={f.count}
              level={f.depth}
              selected={f.active}
              onSelect={() => notes.open_notebook(i)}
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
        </SidebarGroup>
        <NavLink to="/trash" className="side-link">{t("side.trash")}</NavLink>
        <SidebarGroup label={t("side.tags")}>
          {info.tag_count === 0 && <Text className="muted">{t("side.no_tags")}</Text>}
          {tags.map((g, i) => (
            <SidebarItem
              key={g.name}
              label={g.name}
              count={g.count}
              selected={g.active}
              onSelect={() => notes.toggle_tag(i)}
            />
          ))}
        </SidebarGroup>
      </Sidebar>
    </View>
  );
}

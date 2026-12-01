// SPDX-License-Identifier: MIT
//
// Notes: the app root. The app bar (title, search, New, Settings, theme) over one `Routes` table:
// the `Shell` layout (sidebar, list, detail, status bar) with the notebook route nested under it
// (`/notebook/:id` is a layout of its own whose `Outlet` shows the placeholder or, one level down,
// the editor at `/notebook/:id/note/:nid`), the trash, the search results and Settings. The route
// table itself is the composition root's (src/app_root.cpp); a `path` here names one of its patterns.
//
// The window shortcuts are declared here, on the root, and not in the screens that use them: the
// accelerator dispatch of `useHotkeys` does not recurse into child components yet
// (docs/specs/use-hotkeys-v1.md section 11, #1217), so a hook in a screen would register its chord and
// never run its handler. The service decides what a chord means for the route it is on (Delete trashes
// the open note, the checked rows or asks to delete for good in the trash). Chords that need the text
// field to keep them (Delete, Space, Enter, the arrows, Ctrl+A) are not `allowInTextInput`.

import {
  TextChangeEvent,
  useHotkeys,
  useRef,
  useService,
  useObservable,
} from "tessera";
import { Routes, Route, NavLink } from "react-router-dom";
import { useTranslation } from "react-i18next";
import { Button } from "tessera-ui/Button";
import { Spacer } from "tessera-ui/Spacer";
import { Info } from "./note";
import { Shell } from "./Shell";
import { NotebookFrame } from "./NotebookFrame";
import { EditorPlaceholder } from "./EditorPlaceholder";
import { NoteEditor } from "./NoteEditor";
import { TrashDetail } from "./TrashDetail";
import { SettingsPage } from "./SettingsPage";
import { useNotesUi } from "./store";

export function App() {
  const { t } = useTranslation();
  const notes = useService<NotesService>();
  const info = useObservable(notes.info);
  const dark = useNotesUi((s) => s.dark);
  const setDark = useNotesUi((s) => s.setDark);
  const scale = useNotesUi((s) => s.scale);
  const search = useRef<TextInput>(null);
  // Note: bind::search_changed
  const onSearch = (e: TextChangeEvent): void => {};
  const create = useHotkeys({
    chords: "ctrl+n",
    allowInTextInput: true,
    onTrigger: () => notes.new_note(),
  });
  const save = useHotkeys({
    chords: "ctrl+s",
    allowInTextInput: true,
    onTrigger: () => notes.commit(),
  });
  const find = useHotkeys({
    chords: "ctrl+f",
    allowInTextInput: true,
    onTrigger: () => search.focus(),
  });
  const undo = useHotkeys({
    chords: "ctrl+z",
    allowInTextInput: true,
    onTrigger: () => notes.undo(),
  });
  const redo = useHotkeys({
    chords: "ctrl+y,ctrl+shift+z",
    allowInTextInput: true,
    onTrigger: () => notes.redo(),
  });
  const remove = useHotkeys({ chords: "delete", onTrigger: () => notes.delete_key() });
  const escape = useHotkeys({
    chords: "escape",
    allowInTextInput: true,
    onTrigger: () => notes.escape_key(),
  });
  const down = useHotkeys({ chords: "arrowdown", onTrigger: () => notes.move(1) });
  const up = useHotkeys({ chords: "arrowup", onTrigger: () => notes.move(-1) });
  const enter = useHotkeys({ chords: "enter", onTrigger: () => notes.open_selected() });
  const first = useHotkeys({
    chords: "ctrl+enter",
    allowInTextInput: true,
    onTrigger: () => notes.open_selected(),
  });
  const check = useHotkeys({ chords: "space", onTrigger: () => notes.toggle_check() });
  const all = useHotkeys({ chords: "ctrl+a", onTrigger: () => notes.check_all() });
  return (
    <View className={`app scale-${scale}`}>
      <View className="bar" role="banner">
        <Text className="brand">{t("app.title")}</Text>
        <View className="menu-btn">
          <Button
            label={t("bar.menu")}
            size="sm"
            variant="ghost"
            onPress={() => notes.toggle_menu()}
          >
            <Text>{t("bar.menu")}</Text>
          </Button>
        </View>
        <TextInput
          ref={search}
          className="search"
          aria-label={t("bar.search")}
          placeholder={t("bar.search")}
          value={info.query}
          onChange={onSearch}
        />
        <Button label={t("list.new")} size="sm" variant="primary" onPress={() => notes.new_note()}>
          <Text>{t("list.new")}</Text>
        </Button>
        <NavLink to="/settings" className="nav">{t("nav.settings")}</NavLink>
        <Button
          label={t("bar.theme")}
          size="sm"
          variant="ghost"
          onPress={() => setDark(!dark)}
        >
          <Text>{t("bar.theme")}</Text>
        </Button>
      </View>
      <Routes>
        <Route path="/" element={<Shell />}>
          <Route path="/notebook/:id" element={<NotebookFrame />}>
            <Route index element={<EditorPlaceholder />} />
            <Route path="/notebook/:id/note/:nid" element={<NoteEditor />} />
          </Route>
          <Route path="/trash" element={<TrashDetail />} />
          <Route path="/search" element={<EditorPlaceholder />} />
          <Route path="/settings" element={<SettingsPage />} />
        </Route>
      </Routes>
    </View>
  );
}

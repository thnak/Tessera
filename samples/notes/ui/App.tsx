// SPDX-License-Identifier: MIT
//
// Notes: the app root. One `Routes` table over a layout (`Shell`, which owns the app bar and the theme
// toggle) and three screens: the list, the editor (new notes are `/note/0`) and Settings. The route
// table itself is the composition root's (src/app_root.cpp); a `path` here names one of its patterns.
//
// The window shortcuts are declared here, on the root, and not in the screens that use them: the
// accelerator dispatch of `useHotkeys` does not recurse into child components yet
// (docs/specs/use-hotkeys-v1.md section 11), so a hook in Shell or NoteList would register its chord
// and never run its handler. The service ignores a chord on a route it does not belong to (Ctrl+S
// outside the editor, Enter and the arrows outside the list).

import { useHotkeys, useService } from "tessera";
import { Routes, Route } from "react-router-dom";
import { Shell } from "./Shell";
import { NoteList } from "./NoteList";
import { NoteEditor } from "./NoteEditor";
import { SettingsPage } from "./SettingsPage";

export function App() {
  const notes = useService<NotesService>();
  const create = useHotkeys({
    chords: "ctrl+n",
    allowInTextInput: true,
    onTrigger: () => notes.open(0),
  });
  const save = useHotkeys({
    chords: "ctrl+s",
    allowInTextInput: true,
    onTrigger: () => notes.commit(),
  });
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
  return (
    <View className="app">
      <Routes>
        <Route path="/" element={<Shell />}>
          <Route index element={<NoteList />} />
          <Route path="/note/:id" element={<NoteEditor />} />
          <Route path="/settings" element={<SettingsPage />} />
        </Route>
      </Routes>
    </View>
  );
}

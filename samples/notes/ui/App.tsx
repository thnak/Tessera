// SPDX-License-Identifier: MIT
//
// Notes: the app root. One `Routes` table over a layout (`Shell`, which owns the app bar and the theme
// toggle) and three screens: the list, the editor (new notes are `/note/0`) and Settings. The route
// table itself is the composition root's (src/app_root.cpp); a `path` here names one of its patterns.
//
// The root declares nothing of its own: the services reach every screen through mount(context), and
// each shortcut is declared in the screen that uses it (Ctrl+N in Shell, Ctrl+S in NoteEditor, the
// arrows and Enter in NoteList). The service ignores a chord on a route it does not belong to.

import { Routes, Route } from "react-router-dom";
import { Shell } from "./Shell";
import { NoteList } from "./NoteList";
import { NoteEditor } from "./NoteEditor";
import { SettingsPage } from "./SettingsPage";

export function App() {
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

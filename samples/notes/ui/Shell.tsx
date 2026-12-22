// SPDX-License-Identifier: MIT
//
// The layout of every route: sidebar | list pane | detail (the `Outlet`) over the status bar. The
// body's classes carry the view and whether a note is open, which the stylesheet turns into the
// narrow-window behavior: below 760px the sidebar hides behind the Menu button and the list and the
// detail take turns.

import { Children, useService, useObservable } from "tessera";
import { Outlet } from "react-router-dom";
import { Info } from "./note";
import { NotesNav } from "./NotesNav";
import { ListPane } from "./ListPane";
import { StatusBar } from "./StatusBar";

export type ShellProps = { children: Children };

export function Shell({ children }: ShellProps) {
  const notes = useService<NotesService>();
  const info = useObservable(notes.info);
  return (
    <View className="shell">
      <View className={`body view-${info.view} ${info.editing ? "is-editing" : "is-listing"} ${info.menu ? "menu-open" : "menu-closed"}`}>
        <NotesNav />
        <ListPane />
        <View className="detail"><Outlet /></View>
      </View>
      <StatusBar />
    </View>
  );
}

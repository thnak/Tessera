// SPDX-License-Identifier: MIT
//
// The layout route of `/notebook/:id`: the breadcrumb over whatever the nested route shows (the
// placeholder at `/notebook/:id`, the editor at `/notebook/:id/note/:nid`). `Outlet` is the slot.

import { Children, useService, useObservable } from "tessera";
import { Outlet } from "react-router-dom";
import { useTranslation } from "react-i18next";
import { Info } from "./note";

export type NotebookFrameProps = { children: Children };

export function NotebookFrame({ children }: NotebookFrameProps) {
  const { t } = useTranslation();
  const notes = useService<NotesService>();
  const info = useObservable(notes.info);
  return (
    <View className="frame">
      {info.heading === "" && <Text className="crumb">{t("list.all")}</Text>}
      {info.heading !== "" && <Text className="crumb">{info.heading}</Text>}
      <View className="frame-body"><Outlet /></View>
    </View>
  );
}

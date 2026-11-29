// SPDX-License-Identifier: MIT
//
// The layout of every route: the app bar (title, the two NavLinks, the note count, the theme
// toggle) over the matching screen, which the `Outlet` shows. `useHotkeys` makes Ctrl+N a window
// shortcut that opens a blank note, from any route.

import { Children, useHotkeys, useService, useObservable, useThemeState } from "tessera";
import { Outlet, NavLink } from "react-router-dom";
import { useTranslation } from "react-i18next";
import { Button } from "tessera-ui/Button";
import { Spacer } from "tessera-ui/Spacer";
import { useNotesUi } from "./store";

export type ShellProps = { children: Children };

export function Shell({ children }: ShellProps) {
  const { t } = useTranslation();
  const notes = useService<NotesService>();
  const count = useObservable(notes.count);
  const create = useHotkeys({
    chords: "ctrl+n",
    allowInTextInput: true,
    onTrigger: () => notes.open(0),
  });
  const [theme, setTheme] = useThemeState();
  const dark = useNotesUi((s) => s.dark);
  const setDark = useNotesUi((s) => s.setDark);
  return (
    <View className="shell">
      <View className="bar">
        <Text className="brand">{t("app.title")}</Text>
        <NavLink to="/" end className="nav">{t("nav.notes")}</NavLink>
        <NavLink to="/settings" className="nav">{t("nav.settings")}</NavLink>
        <Spacer />
        <Text className="count">{t("bar.count", { count: count })}</Text>
        <Button
          label={t("bar.theme")}
          onPress={() => {
            if (dark) {
              setDark(false);
              setTheme("instrument-light");
            } else {
              setDark(true);
              setTheme("instrument-dark");
            }
          }}
        >
          <Text>{t("bar.theme")}</Text>
        </Button>
      </View>
      <View className="screen"><Outlet /></View>
    </View>
  );
}

// SPDX-License-Identifier: MIT
//
// What the detail pane shows when no note is open: the index route of a notebook and the search route.

import { useService, useObservable } from "tessera";
import { useTranslation } from "react-i18next";
import { Button } from "tessera-ui/Button";
import { Heading } from "tessera-ui/Heading";
import { Info } from "./note";

export function EditorPlaceholder() {
  const { t } = useTranslation();
  const notes = useService<NotesService>();
  const info = useObservable(notes.info);
  return (
    <View className="placeholder" role="status" aria-label={t("detail.none")}>
      <Heading level={3}>{t("detail.none")}</Heading>
      <Text className="muted">
        {info.view === "search" ? t("detail.pick_result") : t("detail.pick")}
      </Text>
      {info.view === "notebook" && (
        <Button
          label={t("list.new")}
          size="sm"
          variant="secondary"
          onPress={() => notes.new_note()}
        >
          <Text>{t("list.new")}</Text>
        </Button>
      )}
    </View>
  );
}

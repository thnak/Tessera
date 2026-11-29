// SPDX-License-Identifier: MIT
//
// The status bar: what the view holds, how many rows are checked, the last action (a status code the
// service sets, mapped here to a translated text; "moved to trash" carries an Undo), and the save
// state of the library: Saved, Unsaved changes (the open draft differs from the stored note), Saving,
// or a failed write.

import { useService, useObservable } from "tessera";
import { useTranslation } from "react-i18next";
import { Button } from "tessera-ui/Button";
import { Spacer } from "tessera-ui/Spacer";
import { Info } from "./note";

export function StatusBar() {
  const { t } = useTranslation();
  const notes = useService<NotesService>();
  const info = useObservable(notes.info);
  const shown = useObservable(notes.shown);
  const total = useObservable(notes.total);
  const checked = useObservable(notes.checked_count);
  const n = useObservable(notes.status_n);
  return (
    <View className="statusbar" role="status" aria-label={t("status.label")}>
      <Text className="muted">{t("status.counts", { shown: shown, total: total })}</Text>
      {info.checked > 0 && <Text className="muted">{t("bulk.selected", { count: checked })}</Text>}
      {info.status === "saved_note" && <Text className="status-msg">{t("status.saved_note")}</Text>}
      {info.status === "trashed" && (
        <Text className="status-msg">{t("status.trashed", { count: n })}</Text>
      )}
      {info.status === "restored" && (
        <Text className="status-msg">{t("status.restored", { count: n })}</Text>
      )}
      {info.status === "deleted" && (
        <Text className="status-msg">{t("status.deleted", { count: n })}</Text>
      )}
      {info.status === "pinned" && (
        <Text className="status-msg">{t("status.pinned", { count: n })}</Text>
      )}
      {info.status === "unpinned" && (
        <Text className="status-msg">{t("status.unpinned", { count: n })}</Text>
      )}
      {info.status === "moved" && (
        <Text className="status-msg">{t("status.moved", { count: n })}</Text>
      )}
      {info.status === "notebook_added" && (
        <Text className="status-msg">{t("status.notebook_added")}</Text>
      )}
      {info.status === "notebook_deleted" && (
        <Text className="status-msg">{t("status.notebook_deleted", { count: n })}</Text>
      )}
      {info.status === "exporting" && <Text className="status-msg">{t("status.exporting")}</Text>}
      {info.status === "exported" && (
        <Text className="status-msg">{t("status.exported", { count: n })}</Text>
      )}
      {info.status === "export_failed" && (
        <Text className="status-msg">{t("status.export_failed")}</Text>
      )}
      {info.status === "importing" && <Text className="status-msg">{t("status.importing")}</Text>}
      {info.status === "imported" && (
        <Text className="status-msg">{t("status.imported", { count: n })}</Text>
      )}
      {info.status === "import_failed" && (
        <Text className="status-msg">{t("status.import_failed")}</Text>
      )}
      {info.status === "trashed" && info.can_untrash && (
        <Button
          label={t("status.undo")}
          size="sm"
          variant="ghost"
          onPress={() => notes.undo_trash()}
        >
          <Text>{t("status.undo")}</Text>
        </Button>
      )}
      {info.status !== "" && (
        <Button
          label={t("status.dismiss")}
          size="sm"
          variant="ghost"
          onPress={() => notes.dismiss_status()}
        >
          <Text>{"\u00D7"}</Text>
        </Button>
      )}
      <Spacer />
      {info.save === "saved" && <Text className="save save-ok">{t("save.saved")}</Text>}
      {info.save === "dirty" && <Text className="save save-dirty">{t("save.dirty")}</Text>}
      {info.save === "saving" && <Text className="save save-busy">{t("save.saving")}</Text>}
      {info.save === "error" && <Text className="save save-error">{t("save.error")}</Text>}
    </View>
  );
}

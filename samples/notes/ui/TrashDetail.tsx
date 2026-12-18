// SPDX-License-Identifier: MIT
//
// The detail pane of the trash route: a read-only preview of the note under the cursor (the service
// puts it in `current`) and the two actions on it. Deleting for good asks first (ListPane shows a
// modal AlertDialog).

import { useService, useObservable } from "tessera";
import { useTranslation } from "react-i18next";
import { Button } from "tessera-ui/Button";
import { Heading } from "tessera-ui/Heading";
import { Note, Info, Block } from "./note";
import { MdRun } from "./MdRun";

export function TrashDetail() {
  const { t } = useTranslation();
  const notes = useService<NotesService>();
  const current = useObservable(notes.current);
  const info = useObservable(notes.info);
  const blocks = useObservable(notes.blocks);
  return (
    <View className="editor">
      {info.shown === 0 && <Text className="empty">{t("trash.none")}</Text>}
      {info.shown > 0 && (
        <View className="trash-detail">
          <Heading level={2}>{current.title}</Heading>
          <Text className="muted">{t("trash.note_hint")}</Text>
          <View className="preview" role="article" aria-label={t("edit.preview")}>
            {blocks.map((b, i) => <MdRun key={i} kind={b.kind} text={b.text} />)}
          </View>
          <View className="actions">
            <Button label={t("trash.restore")} variant="secondary" onPress={() => notes.restore()}>
              <Text>{t("trash.restore")}</Text>
            </Button>
            <Button label={t("trash.purge")} variant="danger" onPress={() => notes.ask("purge")}>
              <Text>{t("trash.purge")}</Text>
            </Button>
          </View>
        </View>
      )}
    </View>
  );
}

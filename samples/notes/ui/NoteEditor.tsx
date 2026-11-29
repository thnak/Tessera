// SPDX-License-Identifier: MIT
//
// The detail route (`/note/:id`; id 0 is a new note): a title field, a body area, Save, Delete and
// Back. The draft lives in the NotesService (`current`, edited through `edit_title`/`edit_body`), so
// the screen holds no state and survives a re-mount. The fields are the raw TextInput/TextArea
// intrinsics styled with the library's `ttf-*` classes, because the library TextField keeps its value
// private and reports edits through a payload-free `onChange` (a string is not a callback payload
// in V1). Ctrl+S (declared below) saves the same draft, including while a field has focus.

import { TextChangeEvent, useHotkeys, useService, useObservable } from "tessera";
import { Note } from "./note";
import { useNavigate, useParams } from "react-router-dom";
import { useTranslation } from "react-i18next";
import { Button } from "tessera-ui/Button";
import { Spacer } from "tessera-ui/Spacer";

export function NoteEditor() {
  const { t } = useTranslation();
  const navigate = useNavigate();
  const { id } = useParams();
  const notes = useService<NotesService>();
  const current = useObservable(notes.current);
  const save = useHotkeys({
    chords: "ctrl+s",
    allowInTextInput: true,
    onTrigger: () => notes.commit(),
  });
  // Note: bind::title_changed
  const onTitle = (e: TextChangeEvent): void => {};
  // Note: bind::body_changed
  const onBody = (e: TextChangeEvent): void => {};
  return (
    <View className="editor">
      <Text className="crumb">{t("edit.heading", { id: id })}</Text>
      <View className="ttf">
        <Text className="ttf-label">{t("edit.title")}</Text>
        <TextInput
          className="ttf-input"
          aria-label={t("edit.title")}
          value={current.title}
          onChange={onTitle}
        />
        {current.title === "" && <Text className="ttf-error">{t("edit.title_required")}</Text>}
      </View>
      <View className="ttf">
        <Text className="ttf-label">{t("edit.body")}</Text>
        <TextArea
          className="ttf-area"
          aria-label={t("edit.body")}
          value={current.body}
          onChange={onBody}
        />
      </View>
      <View className="actions">
        <Button label={t("edit.back")} onPress={() => navigate("/")}>
          <Text>{t("edit.back")}</Text>
        </Button>
        <Spacer />
        <Button
          label={t("edit.delete")}
          variant="danger"
          onPress={() => {
            notes.remove_current();
            navigate("/");
          }}
        >
          <Text>{t("edit.delete")}</Text>
        </Button>
        <Button
          label={t("edit.save")}
          variant="primary"
          disabled={current.title === ""}
          onPress={() => {
            notes.commit();
            navigate("/");
          }}
        >
          <Text>{t("edit.save")}</Text>
        </Button>
      </View>
    </View>
  );
}

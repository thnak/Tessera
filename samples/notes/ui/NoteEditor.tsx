// SPDX-License-Identifier: MIT
//
// The detail route (`/notebook/:id/note/:nid`, nested under NotebookFrame; id 0 is a new note): title,
// tags, the body as an editable area or a markdown-lite preview, and the actions. The draft lives in
// the NotesService (`current`, edited through the native handlers below), so the screen holds one
// bit of state (edit or preview) and survives a re-mount. Ctrl+S, Ctrl+Z and Ctrl+Y (declared on
// the root, ui/App.tsx) act on the same draft, including while a field has focus.
//
// The fields are the raw TextInput/TextArea intrinsics styled with the library's `ttf-*` classes,
// because the library TextField keeps its value private and reports edits through a payload-free
// `onChange` (#1091).

import { TextChangeEvent, useService, useObservable, useState } from "tessera";
import { useTranslation } from "react-i18next";
import { Button } from "tessera-ui/Button";
import { Spacer } from "tessera-ui/Spacer";
import { Tab } from "tessera-ui/Tab";
import { Tabs } from "tessera-ui/Tabs";
import { Note, Folder, Info, Block } from "./note";
import { MdRun } from "./MdRun";

export function NoteEditor() {
  const { t } = useTranslation();
  const notes = useService<NotesService>();
  const current = useObservable(notes.current);
  const info = useObservable(notes.info);
  const blocks = useObservable(notes.blocks);
  const folders = useObservable(notes.folders);
  const words = useObservable(notes.words);
  const chars = useObservable(notes.chars);
  const [preview, setPreview] = useState<boolean>(false);
  // Note: bind::title_changed
  const onTitle = (e: TextChangeEvent): void => {};
  // Note: bind::body_changed
  const onBody = (e: TextChangeEvent): void => {};
  // Note: bind::tags_changed
  const onTags = (e: TextChangeEvent): void => {};
  return (
    <View className="editor">
      <View className="actions">
        <Button
          label={t("edit.back")}
          size="sm"
          variant="ghost"
          onPress={() => notes.close_editor()}
        >
          <Text>{t("edit.back")}</Text>
        </Button>
        <Button
          label={t("edit.undo")}
          size="sm"
          variant="ghost"
          disabled={!info.can_undo}
          onPress={() => notes.undo()}
        >
          <Text>{t("edit.undo")}</Text>
        </Button>
        <Button
          label={t("edit.redo")}
          size="sm"
          variant="ghost"
          disabled={!info.can_redo}
          onPress={() => notes.redo()}
        >
          <Text>{t("edit.redo")}</Text>
        </Button>
        <Button
          label={current.pinned ? t("edit.unpin") : t("edit.pin")}
          size="sm"
          variant={current.pinned ? "secondary" : "ghost"}
          onPress={() => notes.toggle_pin_current()}
        >
          <Text>{current.pinned ? t("edit.unpin") : t("edit.pin")}</Text>
        </Button>
        <Spacer />
        <Button
          label={t("edit.delete")}
          size="sm"
          variant="danger"
          onPress={() => notes.trash_current()}
        >
          <Text>{t("edit.delete")}</Text>
        </Button>
        <Button
          label={t("edit.save")}
          size="sm"
          variant="primary"
          disabled={current.title === ""}
          onPress={() => notes.commit()}
        >
          <Text>{t("edit.save")}</Text>
        </Button>
      </View>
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
        <Text className="ttf-label">{t("edit.tags")}</Text>
        <TextInput
          className="ttf-input"
          aria-label={t("edit.tags")}
          placeholder={t("edit.tags_hint")}
          value={current.tags}
          onChange={onTags}
        />
      </View>
      <View className="moves">
        <Text className="muted">{t("edit.notebook")}</Text>
        {folders.map((f, i) => (
          <Button
            key={f.id}
            label={f.name}
            size="sm"
            variant={f.id === current.notebook ? "secondary" : "ghost"}
            onPress={() => notes.move_current(i)}
          >
            <Text>{f.name}</Text>
          </Button>
        ))}
      </View>
      <Tabs label={t("edit.mode")}>
        <Tab label={t("edit.write")} selected={!preview} onSelect={() => setPreview(false)}>
          <Text>{t("edit.write")}</Text>
        </Tab>
        <Tab label={t("edit.preview")} selected={preview} onSelect={() => setPreview(true)}>
          <Text>{t("edit.preview")}</Text>
        </Tab>
      </Tabs>
      {!preview && (
        <TextArea
          className="ttf-area"
          aria-label={t("edit.body")}
          value={current.body}
          onChange={onBody}
        />
      )}
      {preview && (
        <View className="preview" role="article" aria-label={t("edit.preview")}>
          {blocks.map((b, i) => <MdRun key={i} kind={b.kind} text={b.text} />)}
        </View>
      )}
      <View className="doc-meta">
        <View className="meta-pair">
          <Text className="muted">{t("meta.words", { count: words })}</Text>
          <Text className="muted">{t("meta.chars", { count: chars })}</Text>
        </View>
        {current.created !== "" && (
          <View className="meta-pair">
            <Text className="muted">{t("meta.created")}</Text>
            <Text className="muted">{current.created}</Text>
          </View>
        )}
        {current.updated !== "" && (
          <View className="meta-pair">
            <Text className="muted">{t("meta.updated")}</Text>
            <Text className="muted">{current.updated}</Text>
          </View>
        )}
        {current.place !== "" && <Text className="muted">{current.place}</Text>}
      </View>
    </View>
  );
}

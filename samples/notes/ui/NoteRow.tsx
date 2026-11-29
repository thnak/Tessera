// SPDX-License-Identifier: MIT
//
// One row of the notes list. It is a component so the VirtualList can hold a clickable row: the
// item template of a VirtualList takes a component instance (issue #1219), whose props are bound
// per realized row. `onOpen` receives the row's `noteId` instead of closing over the item, because
// a callback that reads a loop record is not supported yet (see docs/guides/native-app.md).

export type NoteRowProps = {
  noteId: int;
  title: string;
  updated: string;
  marker: string;
  onOpen: (id: int) => void;
};

export function NoteRow({ noteId, title, updated, marker, onOpen }: NoteRowProps) {
  return (
    <View className="row" role="listitem" onClick={() => onOpen(noteId)}>
      <Text className="row-mark">{marker}</Text>
      <Text className="row-title">{title}</Text>
      <Text className="row-meta">{updated}</Text>
    </View>
  );
}

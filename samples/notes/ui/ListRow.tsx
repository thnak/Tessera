// SPDX-License-Identifier: MIT
//
// One row of the list pane. It is a component so a VirtualList can hold a clickable row (an item
// template takes a component instance, #1219): the lead (cursor mark and check box)
// calls `onCheck` and the rest `onPick`, each with the row's id: a callback that reads a loop record
// is not supported yet (#1239), and a callback prop takes one parameter, so Ctrl+click is not available.

export type ListRowProps = {
  rowId: int;
  mark: string;
  check: string;
  pin: string;
  title: string;
  tpre: string;
  thit: string;
  tpost: string;
  snippet: string;
  pre: string;
  hit: string;
  post: string;
  tags: string;
  updated: string;
  onPick: (id: int) => void;
  onCheck: (id: int) => void;
};

export function ListRow({
  rowId,
  mark,
  check,
  pin,
  title,
  tpre,
  thit,
  tpost,
  snippet,
  pre,
  hit,
  post,
  tags,
  updated,
  onPick,
  onCheck,
}: ListRowProps) {
  return (
    <View className="row" role="listitem">
      <View className="row-lead" onClick={() => onCheck(rowId)}>
        <Text className="row-mark">{mark}</Text>
        <Text className="row-check">{check}</Text>
      </View>
      <View className="row-main" onClick={() => onPick(rowId)}>
        <View className="row-line">
          <Text className="row-pin">{pin}</Text>
          <Text className="row-title">{title}</Text>
          <Text className="row-title">{tpre}</Text>
          <Text className="hl">{thit}</Text>
          <Text className="row-title">{tpost}</Text>
          <View className="grow"></View>
          <Text className="row-meta">{updated}</Text>
        </View>
        <View className="row-line">
          <Text className="row-snippet">{snippet}</Text>
          <Text className="row-snippet">{pre}</Text>
          <Text className="hl">{hit}</Text>
          <Text className="row-snippet">{post}</Text>
          <View className="grow"></View>
          <Text className="row-tags">{tags}</Text>
        </View>
      </View>
    </View>
  );
}

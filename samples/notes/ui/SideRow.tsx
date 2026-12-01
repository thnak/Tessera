// SPDX-License-Identifier: MIT
//
// One clickable row of the sidebar: a notebook (indented by `depth`), a tag, or "All notes". The
// list rows of the sidebar are eager component instances, so unlike a VirtualList row they can carry
// a callback prop; the parent's handler captures the loop index (a record field of the loop item
// cannot be captured yet).

export type SideRowProps = {
  text: string;
  total: int;
  depth: int;
  active: bool;
  onPick: () => void;
};

export function SideRow({ text, total, depth, active, onPick }: SideRowProps) {
  return (
    <View
      role="button"
      tabIndex={0}
      aria-label={text}
      aria-current={active}
      className={`srow srow-d${depth} ${active ? "srow-on" : "srow-off"}`}
      onClick={() => onPick()}
    >
      <Text className="srow-text">{text}</Text>
      <Text className="srow-count">{`${total}`}</Text>
    </View>
  );
}

// SPDX-License-Identifier: MIT

// `TreeLeaf`, a childless node of a `Tree` (docs/specs/components/Tree.md). Same row as a
// `TreeItem` without the twisty's meaning: no `aria-expanded`, nothing to open. `selected` is the
// caller's highlight, `onSelect` fires on a click, Enter or Space (the button's keyboard click),
// and a disabled leaf never calls it. Parts: `ttree-node`, `ttree-row`, `ttree-twisty` (an empty
// spacer so labels align with sibling branches), `ttree-label`, from `tree.css`.

export type TreeLeafProps = {
  label: string;
  selected?: boolean;
  disabled?: boolean;
  onSelect?: () => void;
};

export function TreeLeaf({ label, selected = false, disabled = false, onSelect }: TreeLeafProps) {
  return (
    <View role="listitem" className="ttree-node">
      <View
        role="button"
        tabIndex={0}
        aria-label={label}
        aria-selected={selected}
        aria-disabled={disabled}
        className={`ttree-row ${selected ? "ttree-row-on" : "ttree-row-off"} ${disabled ? "ttree-disabled" : "ttree-enabled"}`}
        onClick={(e: ClickEvent) => {
          disabled && e.stopPropagation();
          !disabled && onSelect();
        }}
      >
        <View className="ttree-twisty" aria-hidden={true} />
        <Text className="ttree-label">{label}</Text>
      </View>
    </View>
  );
}

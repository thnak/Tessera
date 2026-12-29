// SPDX-License-Identifier: MIT

// `TreeItem`, an expandable branch of a `Tree` (docs/specs/components/Tree.md). `label` names the
// row; the Children slot holds the nested `TreeItem`/`TreeLeaf` nodes, shown only while the branch
// is open (a closed body is `display: none`, so it leaves layout, events, focus and the
// accessibility tree). `defaultExpanded` is the initial state; the branch owns it afterwards.
// `selected` is the caller's highlight (`aria-selected` on the row) and `onSelect` fires on every
// activation, including the one that toggles. A disabled branch neither toggles nor reports.
// Parts: `ttree-node`, `ttree-row`, `ttree-twisty`, `ttree-label`, `ttree-group`, from `tree.css`.
//
// Accessibility: a `listitem` wrapping a focusable `button` row named by `label` with
// `aria-expanded`, `aria-selected` and `aria-disabled`. The "+"/"-" twisty is decorative.

import { Children, ClickEvent, useState } from "tessera";

export type TreeItemProps = {
  label: string;
  defaultExpanded?: boolean;
  selected?: boolean;
  disabled?: boolean;
  onSelect?: () => void;
  children: Children;
};

export function TreeItem({
  label,
  defaultExpanded = false,
  selected = false,
  disabled = false,
  onSelect,
  children,
}: TreeItemProps) {
  const [open, setOpen] = useState<boolean>(defaultExpanded);
  return (
    <View role="listitem" className={`ttree-node ${open ? "ttree-open" : "ttree-closed"}`}>
      <View
        role="button"
        tabIndex={0}
        aria-label={label}
        aria-expanded={open ? "true" : "false"}
        aria-selected={selected}
        aria-disabled={disabled}
        className={`ttree-row ${selected ? "ttree-row-on" : "ttree-row-off"} ${disabled ? "ttree-disabled" : "ttree-enabled"}`}
        onClick={(e: ClickEvent) => {
          disabled && e.stopPropagation();
          !disabled && setOpen(!open);
          !disabled && onSelect();
        }}
      >
        <View className="ttree-twisty" aria-hidden={true}><Text>{open ? "-" : "+"}</Text></View>
        <Text className="ttree-label">{label}</Text>
      </View>
      <View role="list" className="ttree-group" style={{ display: open ? "flex" : "none" }}>
        {children}
      </View>
    </View>
  );
}

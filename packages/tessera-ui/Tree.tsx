// SPDX-License-Identifier: MIT

// `Tree`, the labelled hierarchy of the Instrument library (ADR-064 tier 3, docs/specs/components/Tree.md):
// a roving-focus container for `TreeItem` (expandable branch) and `TreeLeaf` (no children) nodes,
// nested by writing one inside another's Children slot, three levels deep at most (the tested
// depth). It owns no state; each branch keeps its own expansion. Parts: `ttree`, from `tree.css`.
//
// Accessibility: the engine's role list has no `tree`/`treeitem` yet, so the container is a
// `list` named by `label` and each node a `listitem` whose focusable row is a `button` with
// `aria-expanded` (the `Details` pattern). `focusGroup="vertical"`: the visible rows are one Tab
// stop, Up and Down rove (a collapsed branch's rows are not rendered, so they are skipped), Home
// and End jump. Enter, Space and click on a row activate it.

import { Children } from "tessera";

export type TreeProps = { label: string; children: Children };

export function Tree({ label, children }: TreeProps) {
  return (
    <View role="list" aria-label={label} focusGroup="vertical" className="ttree">
      {children}
    </View>
  );
}

// SPDX-License-Identifier: MIT

// Moving the side bar group to the other edge of the root split (#1165). The group keeps its id, its tabs, its
// collapsed state and its width; `shell.sideBar` follows, so the activity bar column and the dock agree.

import { cloneLayout, diff, findGroup, groupOfPanel, normalize } from "./tree";
import type { GroupNode, Layout, Result, SplitNode } from "./types";

const SIDE_FRACTION = 0.18;

/** The fraction of the window the group takes when it is a direct child of a root row split, else the default. */
function widthOf(layout: Layout, group: GroupNode): number {
  const root = layout.root;
  if (root.type === "split" && root.dir === "row") {
    const at = root.children.indexOf(group);
    if (at >= 0) {
      return root.sizes[at];
    }
  }
  return SIDE_FRACTION;
}

/** Puts the group holding the Project panel at the `side` edge of the root and records the side in the shell. */
export function setSideBar(layout: Layout, side: "left" | "right"): Result {
  const group = groupOfPanel(layout, "project");
  const unchanged = { layout, change: diff(layout, layout) };
  if (group === null) {
    if (layout.shell.sideBar === side) {
      return unchanged;
    }
    const next = cloneLayout(layout);
    next.shell.sideBar = side;
    return { layout: next, change: diff(layout, next) };
  }
  const first = layout.root.type === "split" && layout.root.dir === "row" ? layout.root.children[0] : layout.root;
  const last = layout.root.type === "split" && layout.root.dir === "row" ? layout.root.children[layout.root.children.length - 1] : layout.root;
  const placed = side === "left" ? first === group : last === group;
  if (placed && layout.shell.sideBar === side) {
    return unchanged;
  }
  const next = cloneLayout(layout);
  next.shell.sideBar = side;
  if (!placed) {
    const share = widthOf(layout, group);
    const moving = findGroup(next, group.id) as GroupNode;
    const keep: GroupNode = { ...moving, panels: [...moving.panels] };
    moving.panels = [];
    const rest = normalize(next.root);
    if (rest === null) {
      return unchanged;
    }
    const wrapped: SplitNode = {
      type: "split",
      dir: "row",
      sizes: side === "left" ? [share, 1 - share] : [1 - share, share],
      children: side === "left" ? [keep, rest] : [rest, keep],
    };
    next.root = normalize(wrapped) ?? next.root;
  }
  return { layout: next, change: diff(layout, next) };
}

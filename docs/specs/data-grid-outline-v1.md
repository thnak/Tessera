# DataGrid groups and tree rows v1

Status: accepted with [ADR-161](../../decisions/ADR-161-data-grid-outline.md) (owner, 2026-12-28); **nothing here
is implemented**. It extends [DataGrid](components/DataGrid.md). "Outline" means rows with levels that open and
close: grouped rows or a tree.

## 1. One model

A C++ `RowOutline` (in `tessera_data_grid`) turns rows, the open set and the sort state into a flat list of
**visible** rows. The grid and `VirtualList` only ever see that list.

```text
OutlineRow: kind (group | data), key, depth, expanded, hasChildren, childCount, position, setSize, item
```

## 2. TSX

The grid still receives no records. A hook builds the list from them, with the same compile-time arrows as
[`option-collections-v1.md`](option-collections-v1.md):

```tsx
// Grouped: one arrow per level
const outline = useRowOutline(orders, {
  getKey: (o) => o.id,
  groupBy: [(o) => o.status],
  sortBy: [(o) => o.customer, (o) => o.amount], // one per column
  sort,
});

// Tree
const outline = useRowOutline(files, {
  getKey: (f) => f.path,
  getParentKey: (f) => f.folder,
  sortBy: [(f) => f.name, (f) => f.size],
  sort,
});
```

The caller renders `outline.rows` with its own row components and calls `outline.toggle(key)`,
`expandAll()` or `collapseAll()`. New parts:

| Part | Draws |
|---|---|
| `DataGridGroupRow` | A heading row: open control, label, count, and optional summary cells ([DataGrid](components/DataGrid.md) section 9.5) |
| `DataGridTreeCell` | The first cell of a tree row: indent by `depth`, open control, content |

## 3. Rules

| Id | Rule |
|---|---|
| OU1 | `groupBy` and `getParentKey` are not used together. |
| OU2 | Sorting MUST NOT move a row out of its group or parent: it orders siblings. Groups are ordered by their value, following the sort direction only when the grouped column is the sorted one. |
| OU3 | Ties keep input order (`stable_sort_rows`). |
| OU4 | The open set is kept by key, so it survives sorting and refresh. |
| OU5 | A row whose parent is missing, or in a cycle, is shown at the top level and reported once. |
| OU6 | The list is rebuilt when rows, the open set or the sort change, never per frame. |
| OU7 | A closed row's descendants are not built. |
| OU8 | Ticking a group or parent selects all the rows under it, closed ones included; clearing it clears them. Its box is mixed when only some are selected. |

Server data: the server groups and sorts, and the app passes `OutlineRow` values itself. A branch can load
its children when first opened and shows a loading or error row meanwhile.

## 4. Keyboard and accessibility

On the first cell, Right opens a closed row and Left closes an open one, or moves to the parent. An outline
grid reports `treegrid`, and each row its level, open state, position and set size.

Missing today: a `treegrid` role token (only `grid` and `gridcell` exist) and the `aria-setsize` and
`aria-posinset` props. `aria-level` and `aria-expanded` exist.

## 5. Not covered

Sticky group headings (virtualization-v1 sticky headers are not built), sorting by several columns (not now),
column filtering, and a detail panel under a row.

## 6. Slices

1. `RowOutline` in C++ with tests (OU1 to OU8).
2. The two parts, keys and accessibility.
3. `useRowOutline`.
4. Lazy children.

## 7. Decisions and open questions

Decided by the owner, 2026-12-28: ticking a group or parent selects its rows; the grid computes only the row
count of a group and the caller passes other totals; no sorting by several columns for now.

Open: what ticking a parent means when its children are **not loaded** yet. Proposed: load them first, show the
box as busy, and select once they arrive, so the grid never claims rows it has not seen.

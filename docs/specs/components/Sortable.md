---
component: Sortable
family: Table and List
tier: 3
status: current
implementation: complete, packages/tessera-ui/Sortable.tsx
verified_by: [library_sortable, gallery_golden_sortable_*]
---

# Sortable

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `items`, `group`, `emptyText`, `moveButtons`, `disabled`, `onMove` | FR1-FR3 |
| Behavior | Controlled reorder by drag, keyboard drag or move buttons | FR1-FR5 |
| Accessibility | `group` and `list` named `label`, focusable `listitem` rows, live announcement | AR1-AR4 |
| Themeability | `sortable.css`, theme tokens only | section 6 |
| Compatibility | Prop names, `onMove` argument order and the accessible names | - |

## 2. Intent and ownership

A list the user puts in order. It is the reorderable counterpart of `List`, built on the engine drag
and drop ([drag-and-drop-v1.md](../drag-and-drop-v1.md)).

- **Owns:** the row look, the move buttons, the announcement text.
- **Does not own:** the order (the caller's data), the drag session and its input rules (the engine).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | `string` | required | Name of the group and list | - |
| `items` | `SortableItemRec[]` (`{ id, label }`) | `[]` | Rows in the caller's order; `id` is unique in the list | Repeated ids share a key |
| `group` | `string` | `"sortable:" + label` | Drag group; two lists with the same label need different groups | - |
| `emptyText` | `string` | `"No items yet"` | Shown with no rows | - |
| `moveButtons` | `boolean` | `true` | "Move up" and "Move down" on each row | - |
| `disabled` | `boolean` | `false` | No drag, no move | - |
| `onMove` | `(fromIndex: int, toIndex: int) => void` | none | 1-based positions before the move | - |

The caller applies a move as:

```tsx
const moved = items.slice(fromIndex - 1, fromIndex);
const rest = [...items.slice(0, fromIndex - 1), ...items.slice(fromIndex)];
setItems([...rest.slice(0, toIndex - 1), ...moved, ...rest.slice(toIndex - 1)]);
```

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A row dropped on another MUST ask to take that row's position. | One rule for both directions. |
| FR2 | The component MUST NOT reorder by itself; it calls `onMove`. | Data is the caller's. |
| FR3 | A disabled list MUST call nothing. | - |
| FR4 | A drop on the row itself or from another group MUST call nothing. | No false change. |
| FR5 | A move button at an end of the list MUST be `aria-disabled` and call nothing. | - |

| State | Carried by | Painted by |
|---|---|---|
| lifted | `tsrt-drag` (`drag.dragging`) | opacity, border |
| drop place | `tsrt-over` (`drop.over`) | accent border, selected fill |
| focus | `:focus-visible` | focus ring |
| disabled | `aria-disabled`, `tsrt-disabled` | disabled opacity |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | Each row MUST be a focusable `listitem` named by its `label`. | 4.1.2 |
| AR2 | Keyboard: Space lifts the focused row, arrows cycle the places, Space or Enter drops, Escape cancels. | 2.1.1 |
| AR3 | With `moveButtons`, each move MUST also be possible with one pointer press, without dragging. | 2.5.7 |
| AR4 | A completed move is announced through a polite live region. | 4.1.3 |

`moveButtons={false}` gives up AR3; the caller then supplies another single-pointer way.

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tsrt`, `tsrt-list` | inherits | Column |
| `tsrt-item`, `tsrt-grip`, `tsrt-label`, `tsrt-move` | inherits | Row parts |
| `tsrt-empty`, `tsrt-hint`, `tsrt-status` | inherits | Text; the last two are visually hidden |

No `::part`, attributes or public variables. Tokens read: surface, border, accent, focus, spacing,
radius, type and `--control-height*`.

## 7. Relationships

Composes `SortableItem` and `VisuallyHidden`; calls `useDraggable` and `useDropTarget`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2, FR4, AR1, AR4 | `library_sortable` | pointer drag both ways, mid-drag marks | order or name differs |
| FR3, FR5 | `library_sortable` | disabled list, end buttons | a move happens |
| AR2 | `library_sortable` | lift, move, drop, cancel | order or focus differs |
| AR3 | `library_sortable` | click and Space on the buttons | no move |
| look | `gallery_golden_sortable_*` | light, dark, high contrast, RTL | pixel diff |

## 9. Current state

Implemented. Gaps are the engine's ([drag-and-drop-v1.md](../drag-and-drop-v1.md) section 7): no
overlay drag layer (a clipping ancestor clips the lifted row), no motion for the rows making room,
no off-screen targets in a windowed list, and the lift and target announcements are silent where
the host supplies no announcement queue. Rows hold a text label only.

## 10. Decisions and open questions

- DEC1: controlled only, like `ListInput`: the order is the caller's data.
- DEC2: positions, not ids, in `onMove`, so one update formula serves drag and buttons.

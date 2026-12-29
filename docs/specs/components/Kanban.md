---
component: Kanban
family: Table and List
tier: 5
status: current
implementation: complete, packages/tessera-ui/Kanban.tsx
verified_by: [library_sortable, gallery_golden_sortable_*]
---

# Kanban

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `columns`, `cards`, `moveButtons`, `disabled`, `onMove` | FR1-FR4 |
| Behavior | Controlled moves within and across columns by drag, keyboard drag or buttons | FR1-FR5 |
| Accessibility | `group`, one `list` per column, focusable `listitem` cards, focus follows, live announcement | AR1-AR5 |
| Themeability | `kanban.css`, theme tokens only | section 6 |
| Compatibility | Prop names, `onMove` arguments and the accessible names | - |

## 2. Intent and ownership

A board of columns whose cards the user moves between states of work, built on the engine drag and
drop ([drag-and-drop-v1.md](../drag-and-drop-v1.md)).

- **Owns:** column and card look, the move buttons, focus on a moved card, the announcement.
- **Does not own:** columns, cards and their order (the caller's data), the drag session (engine).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | `string` | required | Name of the board and its drag group | - |
| `columns` | `KanbanColumnRec[]` (`{ id, title }`) | `[]` | Columns, start to end | - |
| `cards` | `KanbanCardRec[]` (`{ id, title, column }`) | `[]` | Order within a column is the list order; ids unique on the board | A card with an unknown column is not shown |
| `moveButtons` | `boolean` | `true` | Previous column, up, down, next column | - |
| `disabled` | `boolean` | `false` | No drag, no move | - |
| `onMove` | `(card: string, column: string, before: string) => void` | none | Put `card` in `column` before card `before`; `""` means at the end | - |

The caller applies a move as:

```tsx
const title = cards.reduce((all, c) => (c.id === card ? c.title : all), "");
const rest = cards.filter((c) => c.id !== card);
const at = before === "" ? rest.length : rest.findIndex((c) => c.id === before);
setCards([...rest.slice(0, at), { id: card, title: title, column: column }, ...rest.slice(at)]);
```

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A card dropped on a card below it in the same column MUST take its place; on any other card it goes before it. | Matches what the eye expects in both directions. |
| FR2 | A card dropped on a column's end zone MUST go to the end; an empty column is one end zone. | - |
| FR3 | The component MUST NOT move by itself; it calls `onMove`. | Data is the caller's. |
| FR4 | A disabled board MUST call nothing. | - |
| FR5 | A move button with nowhere to go MUST be `aria-disabled` and call nothing. | - |

| State | Carried by | Painted by |
|---|---|---|
| lifted | `tkb-drag` | opacity, border |
| drop place | `tkb-over` on a card or end zone | accent border, selected fill |
| focus | `:focus-visible` | focus ring |
| disabled | `aria-disabled`, `tkb-disabled` | disabled opacity |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | Each column is a `list` named by its title; each card a focusable `listitem` named by its title. | 4.1.2 |
| AR2 | Keyboard: Space lifts, arrows cycle the places in reading order (cards, then each column's end), Space or Enter drops, Escape cancels. | 2.1.1 |
| AR3 | With `moveButtons`, each move MUST also be possible with one pointer press. | 2.5.7 |
| AR4 | A card moved to another column MUST keep the focus there. | 2.4.3 |
| AR5 | A completed move is announced through a polite live region. | 4.1.3 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tkb`, `tkb-columns` | inherits | Board |
| `tkb-col`, `tkb-col-head`, `tkb-cards`, `tkb-end`, `tkb-empty` | inherits | Column |
| `tkb-card`, `tkb-title`, `tkb-moves`, `tkb-move`, `tkb-side` | inherits | Card; `tkb-side` mirrors in RTL |

No `::part`, attributes or public variables. Tokens read: surface, border, accent, focus, spacing,
radius, type and `--control-height*`.

## 7. Relationships

Composes `KanbanColumn`, `KanbanCard` and `VisuallyHidden`; calls `useDraggable`, `useDropTarget`
and `useElementSize` (a moved card takes focus once it has been laid out).

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2, FR3, AR1, AR5 | `library_sortable` | pointer drags, end zone | order or name differs |
| FR4, FR5 | `library_sortable` (FR5); Evidence gap for a disabled board | end buttons | a move happens |
| AR2, AR4 | `library_sortable` | keyboard across columns, cancel, buttons | order or focus differs |
| AR3 | `library_sortable` | the four buttons | no move |
| look | `gallery_golden_sortable_*` | light, dark, high contrast, RTL | pixel diff |

## 9. Current state

Implemented. Not built: column reordering, card content beyond a title, work-in-progress limits and
virtualized or scrolling columns (the drag has no overlay layer, so a scrolling column would clip
the lifted card; [drag-and-drop-v1.md](../drag-and-drop-v1.md) section 7).

## 10. Decisions and open questions

- DEC1: controlled only; ids rather than positions, because a card changes columns.
- DEC2: the end of a column is its own drop place, so the keyboard visits places in reading order.

# OverflowList

A one-line row that shows what fits and a "+N" indicator for the rest, built on the [`useOverflow`](../use-overflow-v1.md) hook. Catalogue parts: List, Items, Overflow indicator.

```text
---
component: OverflowList
family: Table and List
tier: 4
status: draft
implementation: partial (packages/tessera-ui/OverflowList.tsx, overflow-list.css); items past the count are clipped, not removed
verified_by: [library_layout_utility]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `total`, `reserved`, `gap`, `children` | section 3 |
| Behavior | Items that fit show; the rest are clipped and counted | FR1 to FR3 |
| Accessibility | `list`; indicator is a `status` | AR1, AR2 |
| Theming | Three targets | section 6 |
| Compatibility | Gains an item slot when named slots land | DEC1 |

## 2. Intent and ownership

Tag rows, avatar stacks and breadcrumbs often exceed their width; a counted chip beats a wrapped row.

- **Owns:** the row, the measurement call and the indicator.
- **Does not own:** which items matter first, or what opens from the indicator (a Popover the caller adds).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Accessible name | n/a |
| `total` | int | required | Number of children passed | A wrong total gives a wrong count |
| `reserved` | int px | `56` | Width kept for the indicator | n/a |
| `gap` | int px | `8` | Item gap used by the measurement | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The row MUST measure with `useOverflow(row, {reserved, gap})` and MUST NOT measure itself. | One tested measurement, shared with other components. |
| FR2 | The hidden count MUST be `total - count`, clamped to `[0, total]`. | No negative or oversize chips. |
| FR3 | The indicator MUST be shown only while overflowing with a positive hidden count. | A static fit must show nothing extra. |
| FR4 | Items MUST NOT wrap; the row clips (`overflow: hidden`). | A wrapped row is not an overflow list. |
| PR1 | No allocation per frame beyond the hook. | Hook reads the last layout. |

| State | Carried by | Painted by |
|---|---|---|
| fits | indicator `display: none` | `items` |
| overflowing | indicator `display: flex` | `more` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The root is a `list` named by `label`. | 1.3.1 |
| AR2 | The indicator is a `status` named "N more"; clipped items remain in the tree. | 4.1.3 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| List | target | `tofl` |
| Items | target | `tofl-items` row |
| Overflow indicator | target | `tofl-more` and `tofl-more-label` |

- **Attributes:** none.
- **Variables:** none.
- **Theme keys:** `base`.
- **Tokens read:** `--surface-sunken`, `--on-surface-muted`, `--radius-md`, space and font tokens.

## 7. Relationships

- **Hooks:** `useOverflow`, `useRef`. **Families:** Table and List.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR4, AR1, AR2 | `library_layout_utility` (lowers with the hook, validates, sheet classes) | fits, overflowing | Hook not recognised |
| PR1 | Evidence gap: no layout test of the count | all | Wrong count |

## 9. Current state

Implemented as a partial: V1 has one Children slot, so items past the count cannot be dropped from the tree, only clipped. The first frame shows count 0 until a layout pass exists.

## 10. Decisions and open questions

- **DEC1:** clip instead of drop until [named slots](../component-model-v1.md) allow an item template; no rule changes then.
- **Open:** an `onOverflowChange` event.

# SelectableCardGroup

The one-of-many choice drawn as cards, Form Controls family, against the [template](_template.md). Catalogue row: [form-controls.md](../../design/component-catalogue/form-controls.md) (no named parts upstream; this spec supplies them).

```text
---
component: SelectableCardGroup
family: Form Controls
tier: 3
status: draft
implementation: complete, packages/tessera-ui/SelectableCardGroup.tsx, card-action.css
verified_by: [library_action_container]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `options`, `value`, `disabled`, `onChange` | section 3 |
| Behavior | One `radio` card per option; the caller owns the 1-based `value` | FR1 to FR4 |
| Accessibility | `radiogroup`, one roving Tab stop | AR1, AR2 |
| Theming | Targets `tscg`, `tscg-card`, `tscg-on` | section 6 |
| Compatibility | Scalar 1-based `int`, like SegmentedControl | AV1 |

## 2. Intent and ownership

Choose one of a few options that need more room than a segment (a plan, a shipping method). It is [SegmentedControl](SegmentedControl.md) with a card look.

- **Owns:** the card row, roving focus and the checked report.
- **Does not own:** the selection (the caller) and rich per-card content (V1 slots cannot be indexed per row; options are strings).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Group name | Compile error when missing |
| `options` | `string[]` | `[]` | The cards, each a label | Empty draws an empty row |
| `value` | 1-based `int` | `0` | The chosen card; 0 is none | Past the end checks nothing |
| `disabled` | boolean | false | Every card disabled | n/a |
| `onChange` | `(int) => void` | none | Reports the chosen 1-based index | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | One `radio` per `options` entry, in order, named by the entry. | The list is the cards. |
| FR2 | At most one card is checked; choosing one reports its 1-based index. | One-of-many. |
| FR3 | The group is one roving Tab stop: Left/Right move and select, Home/End jump. | Radio-group pattern. |
| FR4 | `disabled` disables every card; a disabled card neither selects nor reports. | Inert group. |
| AV1 | A theme may restyle the cards, not the roles or the scalar value. | One convention. |
| PR1 | One node per option, nothing per frame. | One-time cost. |

| State | Carried by | Painted by |
|---|---|---|
| chosen | `aria-checked="true"`, `tscg-on` | `state:selected` |
| disabled | `aria-disabled`, `tscg-disabled` | `state:disabled` |
| focus-visible | `:focus-visible` | focus ring tokens |

No precedence rules beyond disabled beating select.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | A `radiogroup` named by `label`, each card a `radio` with `aria-checked`, `aria-disabled`. | 4.1.2 |
| AR2 | Left/Right rove and select; the focus ring is at least 2 px. | 2.1.1, 2.4.7 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tscg` | target | The row. |
| `tscg-card` | target | One card. |
| `tscg-label` | target | The card text. |

- **Attributes:** `role="radiogroup"`, `role="radio"`, `aria-checked`, `aria-label`, `aria-disabled`.
- **Variables:** none (the look reads role tokens only).
- **Theme keys:** `base`, `state:selected`, `state:disabled`.
- **Tokens read:** `--surface-raised`, `--surface-hover`, `--surface-pressed`, `--border`, `--accent`, `--on-surface`, `--radius-lg`, `--space-*`, focus ring tokens.

## 7. Relationships

No hooks (the group is the engine's `focusGroup="horizontal"`). Sibling of SegmentedControl, RadioOptions.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR4, AR1 | `library_action_container` | static | wrong roles or value type |
| AR2, AV1, PR1 | Evidence gap: headless key test, no golden | all | n/a |

## 9. Current state

Implemented with string options. Gap: rich card content (title, description, price) needs an indexed slot; tracked with the multi-root/slot work of ADR-064 tier 4 (#1386). A grid wrap is not offered (single row).

## 10. Decisions and open questions

- **DEC1:** string options and a 1-based `int` match SegmentedControl; richer cards are a later slot feature.

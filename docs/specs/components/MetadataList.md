# MetadataList

A titled list of label/value pairs that can collapse; the compact sibling of [Descriptions](Descriptions.md). Row component: `MetadataItem`. Catalogue parts: Title, Label, Metadata, Disclosure.

```text
---
component: MetadataList
family: Table and List
tier: 3
status: draft
implementation: complete (packages/tessera-ui/MetadataList.tsx, MetadataItem.tsx, metadata-list.css)
verified_by: [library_layout_utility]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `title`, `collapsible`, `defaultOpen`, `children`; item `label` | section 3 |
| Behavior | Rows show; a collapsible title toggles them | FR1 to FR3 |
| Accessibility | `group` + `list`; a `button` when collapsible | AR1 to AR3 |
| Theming | Six targets | section 6 |
| Compatibility | Parts are additive | AV1 |

## 2. Intent and ownership

Inspector side panels and detail cards show many small facts. MetadataList is the dense form with an optional disclosure.

- **Owns:** the title row, the open state, the rows container.
- **Does not own:** what a value is (a slot child), sorting, or editing.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `title` | string | required | Header text and accessible name | n/a |
| `collapsible` | bool | `false` | Title becomes a disclosure button | n/a |
| `defaultOpen` | bool | `true` | First state when collapsible | n/a |
| `MetadataItem.label` | string | required | The muted name of a row | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A non-collapsible list MUST always show its rows. | There is no control to reopen them. |
| FR2 | A collapsible list MUST toggle on click and Enter/Space, and a closed body MUST be `display: none`. | Hidden rows leave layout and the tree. |
| FR3 | Each row MUST read label then value. | Order carries the pairing. |
| AV1 | A theme may restyle the parts; the toggle behavior is fixed. | Behavior is the contract. |
| PR1 | State is one bool; rows are caller children. | No per-frame work. |

| State | Carried by | Painted by |
|---|---|---|
| open | class `tml-open`, `aria-expanded=true` | `body` |
| closed | class `tml-closed`, `aria-expanded=false` | `header` |
| focus-visible | `:focus-visible` on `trigger` | `trigger` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The root is a `group` named by `title`; rows are a `list` of `listitem`. | 1.3.1 |
| AR2 | When collapsible the header is a focusable `button` reporting `aria-expanded`. | 4.1.2 |
| AR3 | The disclosure glyph is not the only state signal; `aria-expanded` carries it. | 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Title | target | `tml-title` |
| Label | target | `tml-label` (item) |
| Metadata | target | `tml-value` (item) |
| Disclosure | target | `tml-disclosure` glyph |
| `header`, `trigger`, `body` | target | `tml-header`, `tml-trigger`, `tml-body` |

- **Attributes:** `aria-expanded` on the trigger.
- **Variables:** none yet.
- **Theme keys:** `base`.
- **Tokens read:** `--on-surface`, `--on-surface-muted`, `--focus-ring`, space and font tokens.

## 7. Relationships

- **Composes:** MetadataItem. **Hooks:** none. **Families:** Table and List; sibling of Descriptions.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR3, AR1 to AR3 | `library_layout_utility` (both files lower and validate; sheet classes) | open, closed | Lowering error or missing class |
| AV1, PR1 | Evidence gap: no headless click test | all | Toggle regression |

## 9. Current state

Implemented and shown on the gallery Content page (goldens `content_light` and `content_dark`), with a runtime check in `gallery_catalogue_runtime`.

## 10. Decisions and open questions

- **DEC1:** `MetadataItem` is a separate component as `DescriptionItem` is, because a slot child cannot read its parent.
- **Open:** controlled open state like AccordionItem.

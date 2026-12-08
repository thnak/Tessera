# Descriptions

A read-only list of term/detail pairs, the nearest form of `dl`. The engine has no `term`/`definition` roles, so it is a `list` of `listitem`s.

```text
component: Descriptions
family: Table and List
tier: 2
status: implemented-pending-verification
implementation: complete (packages/tessera-ui/Descriptions.tsx, DescriptionItem.tsx, descriptions.css)
verified_by: []
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `layout`, `bordered`; item `term`, slot | section 3 |
| Behavior | Rows of term and detail, inline or stacked, optionally framed | FR1 to FR4 |
| Accessibility | `list` named by label; items are `listitem`, term read before detail | AR1 to AR3 |
| Theming | Theme tokens only, no colour literals; parts in section 6 | section 6 |
| Compatibility | Closed prop values are never removed in a minor release | AV1 |

## 2. Intent and ownership

- **Owns:** row layout, term column, dividers.
- **Does not own:** the detail content (caller slot), data formatting.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | List name | n/a |
| `layout` | `inline`, `stacked` | `inline` | Term position | no layout rule (column items default) |
| `bordered` | boolean | false | Frame and dividers | n/a |
| item `term` | string | required | Term text | n/a |
| item children | slot | none | Detail | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | `DescriptionItem` MUST draw the `term` and then its slot as the detail. | Document order is the reading order. |
| FR2 | `layout="inline"` MUST put the term in a fixed column beside the detail; `stacked` MUST put it above. | Choice is a container class applied by descendant selector (no context in the subset). |
| FR3 | `bordered` MUST add a frame and a divider under each row. | Dense data needs visible row edges. |
| FR4 | The component MUST NOT take focus or call callbacks. | It is read-only. |
| AV1 | A theme may change colours, spacing and sizes; it may not remove the non-colour signal of a state. | Meaning must survive a monochrome theme. |

| State | Carried by | Painted by |
|---|---|---|
| rest | classes | `tdesc`, `tdesc-item` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | Container is `role="list"` named by `label`. | 1.3.1 |
| AR2 | Each item is `role="listitem"`; term text precedes detail. | 1.3.1 |
| AR3 | Not focusable. | 2.1.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tdesc` | target | List container |
| `tdesc-inline`, `tdesc-stacked`, `tdesc-bordered`, `tdesc-plain` | target | Variant classes |
| `tdesc-item` | target | Row |
| `tdesc-term` | target | Term |
| `tdesc-detail` | target | Detail slot |

- **Attributes:** `role="list"` with `aria-label`; `role="listitem"` on rows.
- **Variables:** none.
- **Theme keys:** `base`, `layout:inline`, `layout:stacked`, `bordered`.
- **Tokens read:** `--surface`, `--border`, `--on-surface`, `--on-surface-muted`, `--radius-md`, spacing, font tokens.

## 7. Relationships

Slot children of `Descriptions` are `DescriptionItem`s. Cousin of `List`/`ListItem`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR4, AR1 to AR3 | Evidence gap: headless test and gallery page pending (see `packages/tessera-ui/_registration/Descriptions.txt`) | all | Wrong role, name, state or class without a rule |

## 9. Current state

`packages/tessera-ui/Descriptions.tsx, DescriptionItem.tsx, descriptions.css` implement the component; nothing is built or registered yet (status: implemented-pending-verification).

- No `term`/`definition` roles in the engine, so AT hears a list, not a description list (engine gap).
- No multi-column (grid) layout of items yet.

## 10. Decisions and open questions

- **DEC1:** `DescriptionItem` is a separate file like `ListItem`, sharing `descriptions.css`.
- **DEC2:** The last row of a bordered list keeps its divider (no `:last-child` reliance).

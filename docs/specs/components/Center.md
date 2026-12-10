# Center

A layout primitive that centres one content box, written against the [template](_template.md) and the [Layout catalogue row](../../design/component-catalogue/layout.md) (parts: Container, Content).

```text
---
component: Center
family: Layout
tier: 1
status: draft
implementation: complete (packages/tessera-ui/Center.tsx, center.css)
verified_by: [library_layout_utility]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `axis`, `children` | section 3 |
| Behavior | Fills its parent and centres one content box on the chosen axis | FR1 to FR3 |
| Accessibility | No role; children keep theirs | AR1 |
| Theming | Two targets (`container`, `content`) | section 6 |
| Compatibility | `axis` closed set; new values are additive | AV1 |

## 2. Intent and ownership

Center removes the repeated "flex, align, justify" trio for empty states, splash content and loading marks. It paints nothing.

- **Owns:** the flex box, the axis choice, and the content part that holds the children.
- **Does not own:** the size of the parent (the layout decides it), the content colours, or any role.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `axis` | `both`, `horizontal`, `vertical` | `both` | Which axes centre the content | An unknown value falls back to no centring (class has no rule) |
| `children` | nodes | empty | The centred content | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The container MUST fill its parent width and grow (`flex-grow: 1`) so there is room to centre in. | A shrink-wrapped box has nothing to centre against. |
| FR2 | `both` MUST centre on both axes; `horizontal` only across the row; `vertical` only down the column. | The axis names the centred direction. |
| FR3 | The content MUST be one `content` part so the children are laid out as a column and may shrink (`min-width: 0`). | Long text must wrap, not overflow. |
| AV1 | A theme may pad the container or cap the content width; it may not change the axis rule. | Centring is the contract. |
| PR1 | Two boxes, no allocation per frame. | Used in many empty states. |

| State | Carried by | Painted by |
|---|---|---|
| rest | class `tctr-<axis>` | `container` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | No role and no tab stop; children keep their own semantics. | 1.3.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `container` | target | `tctr` flex box |
| `content` | target | `tctr-content` column |

- **Attributes:** none.
- **Variables:** none.
- **Theme keys:** `base`.
- **Tokens read:** none; layout only.

## 7. Relationships

- **Composes:** nothing.
- **Hooks:** none.
- **Families:** Layout.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR3, AR1 | `library_layout_utility` (lowers, validates, sheet has the three axis classes) | rest | Lowering error or missing rule |
| AV1, PR1 | Evidence gap: no layout test or allocation probe | all | Off-centre or per-frame allocation |

## 9. Current state

`Center.tsx` and `center.css` implement it. Gap: no layout test proving the centred box position.

## 10. Decisions and open questions

- **DEC1:** `axis` is a string with a closed set, as `Stack` does, because V1 props have no enum type.
- **Open:** whether `inline` (shrink-wrapped) is needed.

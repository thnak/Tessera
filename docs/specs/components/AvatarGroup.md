# AvatarGroup

A row of `Avatar`s with an overflow chip ("+3"), written against the [template](_template.md); anatomy from the [component catalogue](../../design/component-catalogue/content.md) (Avatar children; Overflow indicator).

```text
component: AvatarGroup
family: Content
tier: 3
status: draft
implementation: complete (packages/tessera-ui/AvatarGroup.tsx, avatar-group.css)
verified_by: [library_content]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `overflow`, `overflowLabel`, Children (the Avatars) | section 3 |
| Behavior | Lays the given Avatars in a row; draws "+N" when `overflow` > 0 | FR1 to FR3 |
| Accessibility | `group` named `label`; the chip is an `img` naming the count | AR1, AR2 |
| Theming | Targets `group`, `items`, `overflow` | section 6 |

## 2. Intent and ownership

A stack of people (reviewers, members) is a common read-only identity cluster. A component cannot count or clip its Children, so the owner decides how many Avatars to pass and reports the rest as a number.

- **Owns:** the row layout, the gap and the overflow chip.
- **Does not own:** which Avatars show (the owner passes the first N), each Avatar (see `Avatar`), and the names behind the overflow (the owner may offer a Popover).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Group name ("Reviewers") | Compile error when missing |
| `overflow` | int >= 0 | 0 | Count of people not shown; 0 hides the chip | Negative counts as 0 (no chip) |
| `overflowLabel` | text | "more" | Word after the count in the chip's name | Empty reads just the number |
| children | Avatar nodes | none | The Avatars shown | Any node is accepted; non-Avatar content is the owner's concern |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The Avatars MUST appear in the order given, in one row. | Order is meaning (first = primary). |
| FR2 | The chip MUST be drawn only when `overflow` is above zero and MUST read `+<overflow>`. | No empty chip. |
| FR3 | The chip MUST be the size of a medium Avatar. | Visual rhythm of the row. |
| AV1 | A theme may overlap the Avatars (negative inline margin) and ring them; it may not drop the chip. | Overlap is a look, the count is information. |
| PR1 | Static; no allocation beyond the nodes. | Many groups per list. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tavg` | row |

No precedence rules: one state.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The group MUST be a `group` named `label`; each Avatar keeps its own name. | 1.3.1 |
| AR2 | The chip MUST be an `img` named "<N> <overflowLabel>" so the hidden count is spoken. | 1.1.1, 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Avatar children | delegatesTo | `Avatar` owns its photo, initials and status. |
| Overflow indicator | target | `tavg-overflow`, text `tavg-overflow-text`; `::part(overflow)`. |

- **Attributes:** none beyond ARIA.
- **Variables:** none yet (tokens only).
- **Theme keys:** `base`.
- **Tokens read:** `--space-1`, `--border`, `--border-width`, `--surface-raised`, `--on-surface-muted`, font tokens.

## 7. Relationships

Composes `View` and `Text`; takes `Avatar` as Children. No hooks. Family: Content.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR2, AR2 | `library_content` (lowers; the chip name template and `overflow` prop) | overflow > 0 | Chip missing or unnamed |
| FR1, FR3, AV1, PR1, AR1 | Evidence gap: no headless or golden test yet | all | Wrong order, wrong size |

## 9. Current state

Implemented; the lowering test pins the prop record. Shown on the gallery Content page (goldens `content_light` and `content_dark`). Gap: overlap is not drawn (gap only) until the engine supports a negative margin on the first-child pattern without a first-child selector.

## 10. Decisions and open questions

- **DEC1:** Overflow is a number the owner supplies, since a component cannot clip or count a Children slot.
- **Open:** whether a built-in Popover of the hidden names belongs here (needs a second slot).

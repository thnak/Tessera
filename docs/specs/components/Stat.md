# Stat

The KPI tile: a labelled value with an optional change line and a trend slot (for example a `Sparkline`). It does not format numbers or fetch data.

```text
component: Stat
family: Content
tier: 2
status: implemented-pending-verification
implementation: complete (packages/tessera-ui/Stat.tsx, stat.css)
verified_by: []
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `value`, `delta`, `trend`, `tone`, slot | section 3 |
| Behavior | Draws label, value, optional change line with direction glyph, and a trend slot | FR1 to FR5 |
| Accessibility | `group` named by label; change line is a named `img` | AR1 to AR3 |
| Theming | Theme tokens only, no colour literals; parts in section 6 | section 6 |
| Compatibility | Closed prop values are never removed in a minor release | AV1 |

## 2. Intent and ownership

- **Owns:** tile layout, change-line glyph and tone, accessible naming.
- **Does not own:** number formatting, the meaning of good or bad (caller sets `tone`), the sparkline data.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Metric name | n/a |
| `value` | string | required | Formatted value | n/a |
| `delta` | string | "" | Formatted change, e.g. "+12.4%" | empty hides the line |
| `trend` | `up`, `down`, `flat` | `flat` | Direction glyph and spoken word | acts as `flat` |
| `tone` | `neutral`, `success`, `danger` | `neutral` | Judgement colour | no colour rule: inherits tile colour |
| children | slot | none | Trend slot | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The tile MUST show `label` above `value`, both exactly as given. | Formatting belongs to the caller. |
| FR2 | The change line MUST render only when `delta` is not empty. | An empty line would add blank height. |
| FR3 | The change line MUST show a glyph for `trend` (up triangle, down triangle, dash) next to `delta`. | Direction must not rest on colour alone. |
| FR4 | `tone` MUST colour the change line only (`neutral` muted, `success`, `danger`), independent of `trend`. | Rising churn is up and bad. |
| FR5 | The slot MUST render after the change line. | Sparkline sits at the tile foot. |
| AV1 | A theme may change colours, spacing and sizes; it may not remove the non-colour signal of a state. | Meaning must survive a monochrome theme. |

| State | Carried by | Painted by |
|---|---|---|
| rest | classes | `tstat` |
| tone | `tstat-delta-<tone>` | `tstat-delta` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | Root is `role="group"` named by `label`. | 4.1.2 |
| AR2 | The change line is `role="img"` named "Up|Down|Unchanged" plus `delta`. | 1.4.1 |
| AR3 | The tile is not focusable; no handlers. | 2.1.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tstat` | target | Tile |
| `tstat-label` | target | Muted label |
| `tstat-value` | target | Large value |
| `tstat-delta` | target | Change line |
| `tstat-glyph` | inherits | Direction glyph |
| `tstat-delta-text` | inherits | Delta text |
| `tstat-trend` | target | Slot |

- **Attributes:** `role="group"`, `aria-label`; change line `role="img"`, `aria-label`.
- **Variables:** none.
- **Theme keys:** `base`, `tone:success`, `tone:danger`.
- **Tokens read:** `--surface-raised`, `--border`, `--on-surface`, `--on-surface-muted`, `--success`, `--danger`, spacing, font tokens.

## 7. Relationships

Composes nothing; the slot hosts `Sparkline` or any child. Family: Content.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR5, AR1 to AR3 | Evidence gap: headless test and gallery page pending (see `packages/tessera-ui/_registration/Stat.txt`) | all | Wrong role, name, state or class without a rule |

## 9. Current state

`packages/tessera-ui/Stat.tsx, stat.css` implement the component; nothing is built or registered yet (status: implemented-pending-verification).

- Value size uses `--font-size-title`; there is no display-size token (open).

## 10. Decisions and open questions

- **DEC1:** `trend` and `tone` are separate props because direction is not judgement.
- **DEC2:** `value` and `delta` are strings to avoid number formatting in the subset.

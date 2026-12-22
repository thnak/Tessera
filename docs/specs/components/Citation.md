# Citation

A source reference chip, against the [template](_template.md); anatomy from the [component catalogue](../../design/component-catalogue/content.md) (Container; Icon; Label text; Number).

```text
component: Citation
family: Content
tier: 2
status: draft
implementation: complete (packages/tessera-ui/Citation.tsx, citation.css)
verified_by: [library_content]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `onFollow`, `number`, `disabled` | section 3 |
| Behavior | Press follows the source via the owner's callback | FR1 to FR3 |
| Accessibility | Focusable `link` named "<number>, <label>" | AR1 to AR3 |
| Theming | Targets `container`, `number`, `label`, `icon` | section 6 |

## 2. Intent and ownership

Sourced text needs a compact, focusable reference ("[1] RFC 9110") that is distinct from prose. Navigation belongs to the owner, as with `Link`.

- **Owns:** the pill, the optional number badge, the focus ring and the press-to-callback behavior.
- **Does not own:** where the source is (the owner opens it or scrolls to the footnote), the footnote list, and numbering across a document.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Source name | Compile error when missing |
| `onFollow` | () => void | required | Called on click or Enter | none |
| `number` | int | 0 | Footnote number; 0 hides the badge | Negative hides the badge |
| `disabled` | bool | false | Blocks `onFollow`, sets `aria-disabled` | none |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A click or Enter MUST call `onFollow` once; Space MUST NOT (as `Link`). | Link semantics. |
| FR2 | A disabled Citation MUST NOT call `onFollow`. | Disabled means inert. |
| FR3 | The badge MUST draw only when `number` is above zero. | No "0" badge. |
| AV1 | A theme may change the pill and the glyph. | Look only. |

| State | Carried by | Painted by |
|---|---|---|
| enabled / disabled | `tcit-enabled` / `tcit-disabled`, `aria-disabled` | muted text |
| focus-visible | `:focus-visible` | focus ring |

ORD1: disabled wins over any press.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The root MUST be a focusable `link` named "<number>, <label>" (or the label alone). | 4.1.2 |
| AR2 | The badge and the arrow MUST be `aria-hidden`; the name carries the number. | 1.3.1 |
| AR3 | Focus MUST be visible. | 2.4.7 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Container | target | `tcit` |
| Icon | target | `tcit-icon` (a text arrow glyph; an icon-set glyph when the icon pack ships one). |
| Label text | target | `tcit-label` |
| Number | target | `tcit-number`, `tcit-number-text` |

- **Attributes:** `role="link"`, `aria-disabled`.
- **Variables:** none yet (tokens only).
- **Theme keys:** `base`.
- **Tokens read:** `--accent`, `--on-accent`, `--surface-sunken`, `--border`, `--focus-ring`, `--radius-md`, space and font tokens.

## 7. Relationships

Composes `View` and `Text`; no hooks. Family: Content (and Navigation by behavior; see `Link`).

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR3, AR1 | `library_content` (lowers; click handler present) | enabled, disabled | Missing handler, wrong role |
| AR2, AR3, AV1 | Evidence gap: no headless or golden test | all | Badge read aloud |

## 9. Current state

Implemented. Shown on the gallery Content page (goldens `content_light` and `content_dark`), with a runtime check in `gallery_catalogue_runtime`.

## 10. Decisions and open questions

- **DEC1:** `onFollow` rather than an `href` so routing stays the owner's.
- **Open:** swap the text arrow for an icon-set glyph once `tabler:arrow-up-right` is in `icons.references`.

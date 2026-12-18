---
component: PageControl
family: Navigation
tier: 3
status: current
implementation: complete, implemented-pending-verification (packages/tessera-ui/PageControl.tsx, PageControlDot.tsx, page-control.css)
verified_by: []
---

# PageControl

A dot indicator for a paged surface (carousel, onboarding): one dot per page, the current one filled. Lab-package component; its anatomy is defined here (the catalogue lists none).

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `PageControl{label, count, current, onSelect, pageLabel}`, `PageControlDot{n, total, current, pageLabel, onSelect}` | section 3 |
| Behavior | Controlled; the caller owns the page | FR1 to FR3 |
| Accessibility | `group` of `button`s named "Page n of count" | AR1 to AR3 |
| Theming | `page-control.css`, theme tokens only | section 6 |
| Compatibility | Part and prop names are API | AV1 |

## 2. Intent and ownership

Shows which of a few pages is showing and lets the user jump.

- **Owns:** the dots, the current look, the roving focus.
- **Does not own:** the paged content and the page state (the caller), swipe gestures.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Group name | n/a |
| `count` | 1 to 9 | required | Number of pages (dots written out, no loop in the subset) | Clamped to 1..9 |
| `current` | 1..count | required | Current page, 1-based | Clamped to 1..count |
| `onSelect` | `(page: int) => void` | required | Called with the chosen page | n/a |
| `pageLabel` | string | `Page` | Word in each dot name | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Exactly `count` dots MUST be rendered. | Structure |
| FR2 | Activating a dot other than the current MUST call `onSelect(n)`; the current dot MUST NOT. | Idempotent |
| FR3 | `count` and `current` MUST clamp, never fail. | Robustness |

| State | Carried by | Painted by |
|---|---|---|
| current | `aria-current="page"`, `tpc-on` | accent pill |
| focus-visible | `:focus-visible` | focus ring |


## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The root MUST be a `group` named by `label` and a horizontal focus group. | 1.3.1, 2.1.1 |
| AR2 | Each dot MUST be a `button` named "<pageLabel> n of count" with `aria-current`. | 4.1.2 |
| AR3 | The focusable box MUST be at least 24 px and the current state MUST not be color alone (wider pill). | 2.5.8, 1.4.1 |

Keyboard: One Tab stop; Left and Right rove; Enter and Space select.

## 6. Anatomy, parts and theming

Parts are the catalogue anatomy ([navigation.md](../../design/component-catalogue/navigation.md)) mapped as in
[ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) item 4, written as the node classes the
stylesheet reaches (the library's convention today, see [Breadcrumb](Breadcrumb.md)).

| Part | Mapping | Notes |
|---|---|---|
| Root | target | `tpc` |
| Dot | target | `tpc-dot`, `tpc-on`/`-off` |
| Dot mark | target | `tpc-mark` |

- **Attributes:** `role="group"`, `role="button"`, `aria-label`, `aria-current`.
- **Tokens read:** accent, border-strong, on-surface-muted, focus-ring, control-height-compact, space-*, radius-xl.

## 7. Relationships

No other library components; no hooks. Pairs with a paged container.

## 8. Verification map

Evidence gap: no test yet; the integrator registers the headless expectations in `packages/tessera-ui/_registration/PageControl.txt`, which cover: FR1 to FR3 and AR1 to AR3.

## 9. Current state

Implemented. Gap: more than nine pages needs a windowed form (a later `compact` mode); no vertical orientation (the component keeps its horizontal focus group).

## 10. Decisions and open questions

- DEC1: 1-based `current`, like Pagination.

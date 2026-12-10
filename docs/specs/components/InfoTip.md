---
component: InfoTip
family: Feedback and Status
tier: 6
status: current
implementation: complete, implemented-pending-verification (packages/tessera-ui/InfoTip.tsx, info-tip.css)
verified_by: []
---

# InfoTip

A small info icon button that opens a short help surface beside it.

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `text`, `title`, `open`, `controlled`, `side`, `align`, `onToggle` | section 3 |
| Behavior | Owns its trigger; one `<Overlay layer="overlay" anchor>`; focus stays on the trigger | FR1 to FR4 |
| Dismissal | Escape and a press outside dismiss; the trigger toggles | FR3 |
| Accessibility | Trigger `button` with `aria-expanded`, `aria-describedby`; `region` surface | AR1, AR2 |
| Theming | `info-tip.css`, theme tokens only | section 6 |
| Compatibility | Part and prop names are API | AV1 |

## 2. Intent and ownership

Inline explanation of a term or a field that would clutter the page if always shown. Unlike a Tooltip it opens on press, so it works on touch and with the keyboard; unlike a Popover it holds copy, not controls.

- **Owns:** the trigger, the open state when uncontrolled, the surface box.
- **Does not own:** placement and dismissal (the host), rich or interactive content (use Popover).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Accessible name of the trigger and the surface | n/a |
| `text` | string | required | Help copy | n/a |
| `title` | string | empty | Bold first line; empty hides it | n/a |
| `open`, `controlled` | bool | false, false | Caller-owned state | n/a |
| `side` | `top`, `bottom`, `start`, `end` | `bottom` | Side of the trigger (ADR-100); the host flips it when it does not fit | Unknown token keeps `bottom` |
| `align` | `start`, `center`, `end` | `center` | Alignment on the trigger edge | Unknown token keeps `center` |
| `onToggle` | `() => void` | none | Request to flip; also on host dismissal | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | An InfoTip MUST be one `<Overlay layer="overlay" anchor={trigger} focus="none">` and start closed. | ADR-081 |
| FR2 | Uncontrolled it MUST flip on trigger click, Enter and Space. | Disclosure pattern |
| FR3 | Escape and a press outside MUST dismiss and call `onToggle` once. | Overlay dismissal |
| FR4 | Controlled it MUST show `open` and only call `onToggle`. | Caller owns state |
| FR5 | A closed InfoTip MUST cost no layer node. | Detached owned subtree |

| State | Carried by | Painted by |
|---|---|---|
| open | `aria-expanded`, `tinf-open` | accent glyph |
| focus-visible | `:focus-visible` | focus ring |


## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The trigger MUST be a focusable `button` named by `label` with `aria-expanded` and `aria-describedby` pointing at the surface. | 4.1.2 |
| AR2 | The surface MUST be a `region` named by `label`; focus MUST stay on the trigger. | 1.3.1, 3.2.1 |
| AR3 | The trigger box MUST be at least 24 px. | 2.5.8 |

Keyboard: Enter and Space toggle; Escape closes.

## 6. Anatomy, parts and theming

Parts are the catalogue anatomy ([feedback-and-status.md](../../design/component-catalogue/feedback-and-status.md)) mapped as in
[ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) item 4, written as the node classes the
stylesheet reaches (the library's convention today, see [Breadcrumb](Breadcrumb.md)).

| Part | Mapping | Notes |
|---|---|---|
| Trigger button | target | `tinf`, `tinf-trigger`, `tinf-open`/`-closed` |
| Info icon | delegatesTo | Icon component |
| Help surface | target | `tinf-surface`, `tinf-title`, `tinf-text` |

- **Attributes:** `role="button"`, `role="region"`, `aria-label`, `aria-expanded`, `aria-describedby`.
- **Tokens read:** surface-raised, surface-sunken, surface-hover, surface-pressed, border, on-surface, on-surface-muted, accent, focus-ring, space-*, control-height(-compact), control-padding-x-compact, radius-*, font tokens. shadow-floating-*, font-size-label.

## 7. Relationships

Uses Icon and `<Overlay>`; compare Popover and Tooltip. Hooks: `useRef`, `useState`, `useId`.

## 8. Verification map

Evidence gap: no test yet; the integrator registers the headless expectations in `packages/tessera-ui/_registration/InfoTip.txt`, which cover: FR1 to FR5 and AR1 to AR3.

## 9. Current state

Implemented, pending verification. Gap: no hover open (only press); `focus="none"` on the overlay layer is assumed valid, verify on the box. No arrow.

## 10. Decisions and open questions

- DEC1: press, not hover, so touch and keyboard users reach the help.

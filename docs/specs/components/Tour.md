---
component: Tour
family: Feedback and Status
tier: 6
status: draft
implementation: none, BLOCKED (spec only; no packages/tessera-ui/Tour.tsx)
verified_by: []
---

# Tour

A guided tour: a callout (title, body, step count, controls) pointing at a target element, an anchor ring around the target and a backdrop dimming the rest of the page. Lab-package component. Not implemented: it is blocked on platform capabilities listed in section 9.

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `open`, `step`, `steps`, `onStep`, `onClose`, per-step `target`, `title`, `body` | section 3 |
| Behavior | One modal overlay with a step callout anchored to a target the Tour does not own | FR1 to FR5 |
| Accessibility | `dialog` callout; focus trapped; step count announced | AR1 to AR3 |
| Theming | `tour.css`, theme tokens only | section 6 |
| Compatibility | Draft: nothing is API yet | AV1 |

## 2. Intent and ownership

Walks a first-time user through the controls of a screen, one step at a time, highlighting the control each step is about.

- **Owns:** the step state machine (next, previous, skip, finish), the callout, the step count and the ring and backdrop drawing.
- **Does not own:** the targets (any node on the page), focus trap and inert background (the OverlayHost), persistence of "tour seen" (the app).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Accessible name of the tour dialog | n/a |
| `open` | bool | false | Tour shown | n/a |
| `step` | int, 1-based | 1 | Current step | Clamped to 1..steps |
| `steps` | int | required | Number of steps (fixed set; the subset has no loop over data) | Clamped |
| `onStep` | `(step: int) => void` | none | Next and previous | n/a |
| `onClose` | `() => void` | none | Skip, finish, Escape | n/a |
| step target | a stable node id or ref across components | required | The element the ring surrounds and the callout points at | Missing target centers the callout |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A Tour MUST draw one callout, anchored to the current step's target, in the modal layer. | Overlay |
| FR2 | The ring MUST follow the target through layout, scroll and resize, and the backdrop MUST leave the target visible (cutout). | Spotlight |
| FR3 | Next and Previous MUST call `onStep(step +- 1)`; the last step MUST show a finish control calling `onClose`. | Flow |
| FR4 | Escape and Skip MUST call `onClose`. | Dismissal |
| FR5 | A target that is gone MUST center the callout, never close the tour silently. | Robustness |

| State | Carried by | Painted by |
|---|---|---|
| open | `open` | callout and backdrop shown |
| first/last step | `step`, `steps` | Previous hidden / Finish shown |


## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The callout MUST be a `dialog` named by `label` with the step title as heading; focus MUST move to it on open and return on close. | 2.4.3 |
| AR2 | The step count ("2 of 5") MUST be text, announced on each step change (`useAnnounce`). | 4.1.3 |
| AR3 | The controls MUST be named buttons and the page behind MUST be inert while open. | 4.1.2, 2.1.2 |

Keyboard: Tab inside the callout; Enter activates Next; Escape closes.

## 6. Anatomy, parts and theming

Parts are the catalogue anatomy ([feedback-and-status.md](../../design/component-catalogue/feedback-and-status.md)) mapped as in
[ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) item 4, written as the node classes the
stylesheet reaches (the library's convention today, see [Breadcrumb](Breadcrumb.md)).

| Part | Mapping | Notes |
|---|---|---|
| Callout | target | `ttour` |
| Title | target | `ttour-title` |
| Body | target | `ttour-body` |
| Step count | target | `ttour-count` |
| Controls | delegatesTo | Button (Previous, Next, Skip, Finish) |
| Anchor ring | none | unsettled: needs a node drawn over a foreign target (blocker 2) |
| Backdrop | none | unsettled: needs a scrim with a cutout (blocker 3) |

- **Attributes:** Not defined yet.
- **Tokens read:** surface-raised, border, on-surface, on-surface-muted, accent, backdrop-color, space-*, radius-*, shadow-floating-*.

## 7. Relationships

Would use `<Overlay>` (modal layer), Button and `useAnnounce`; compare Dialog and Popover.

## 8. Verification map

Not applicable: no implementation. A registration file is not written; add one with the implementation.

## 9. Current state

**Blocked, not implemented.** Missing capabilities:

1. **Anchoring to a node of another component.** `<Overlay anchor>` takes a `useRef` of the same component's subtree (overlay-lowering.md); a ref cannot be passed as a prop and a component has no context (component-model-v1.md section 1), so a Tour cannot point at a Button on the page. Needs a stable node-id anchor (`anchorId`), the "re-anchoring by stable id" item deferred in [overlays-and-layers-v1.md](../overlays-and-layers-v1.md) section 10 (lines "Anchor removal closes by default; a stable `uiId` re-anchor is opt-in"). No issue number found.
2. **A highlight ring drawn over a foreign node** (follows the anchor bounds without owning the node): same node-id anchor plus a rect-following decoration layer.
3. **A scrim with a cutout.** The modal scrim is a single full-window rectangle owned by the OverlayHost; a spotlight needs a hole around a rect.
4. **Step content as data: resolved.** List indexing (ADR-134, issue #1610) reads the current step of a record list (`steps[current].title`, out of range the zero value), so steps can be data once blockers 1 to 3 are resolved.

The design here is the target once blockers 1 to 3 are resolved.

## 10. Decisions and open questions

- DEC1: blocked rather than approximated with a centered Dialog, which would not point at anything and would hide the real gap.
- Open question: should the node-id anchor be a prop of `<Overlay>` (`anchorId`) or a new `useAnchor` hook?

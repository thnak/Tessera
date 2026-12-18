# Tour

A component spec in the [template](_template.md) format, written against [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 4 and built on the declarative overlay element of [ADR-081](../../../decisions/ADR-081-declarative-overlay-element.md)
([lowering note](../../design/overlay-lowering.md), host semantics in
[overlays-and-layers-v1.md](../overlays-and-layers-v1.md), issue #1616).

```text
component: Tour
family: Feedback and Status
tier: 6
status: current
implementation: complete, packages/tessera-ui/Tour.tsx, tour.css
verified_by: [ctest library_tour_lowering, library_tour_runtime, overlay_spotlight, lowering_overlay_spotlight]
```

A guided tour: a callout (title, body, step count, controls) pointing at a target element, an anchor
ring around the target and a backdrop dimming the rest of the page. Lab-package component.

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `open`, `steps` (record list), `step`, `onStep`, `onClose`, control labels | section 3 |
| Behavior | One modal overlay with a step callout anchored to a target the Tour does not own | FR1 to FR5 |
| Accessibility | `dialog` callout; focus trapped; step count announced | AR1 to AR3 |
| Theming | `tour.css`, theme tokens only; ring/scrim use the host spotlight defaults | section 6 |
| Compatibility | Draft: nothing is API yet | AV1 |

## 2. Intent and ownership

Walks a first-time user through the controls of a screen, one step at a time, highlighting the
control each step is about.

- **Owns:** the step transitions (next, previous, skip, finish), the callout, the step count and the
  `<Overlay>` request for the ring and cutout.
- **Does not own:** the targets (any node on the page), the anchor tracking, ring and cutout drawing
  (the OverlayHost spotlight), focus trap and inert background (the OverlayHost), persistence of
  "tour seen" (the app).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Accessible name of the tour dialog | n/a |
| `open` | bool | false | Tour shown (controlled) | n/a |
| `step` | int, 1-based | 1 | Current step (controlled) | Clamped to 1..`length(steps)` |
| `steps` | `TourStepRec[]`: `{ target, title, body }` | required | Steps as data; `target` is the stable element id (`id` prop) of a node owned by another component | Empty list draws no overlay |
| `onStep` | `(step: int) => void` | none | Next and previous; the caller writes the new `step` | n/a |
| `onClose` | `() => void` | none | Skip, finish, Escape | n/a |
| `previousLabel`, `nextLabel`, `skipLabel`, `finishLabel` | string | Previous, Next, Skip, Finish | Accessible names of the controls | n/a |
| step target | `steps[step - 1].target` | required | The element the ring surrounds and the callout points at | Missing target centers the callout |

`step` is a controlled input like `open` on `Dialog`: the Tour clamps it, reads
`steps[step - 1].target/title/body` by position (list indexing, ADR-134; out of range is the zero
record), and reports the requested next/previous step through `onStep`. `steps` is a record-list
prop: an array of object literals, a held `useState<TourStepRec[]>` list or a derived list.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A Tour MUST draw one callout, anchored to the current step's target by stable element id, in the modal layer. | Overlay |
| FR2 | The ring MUST follow the target through layout, scroll and resize, and the backdrop MUST leave the target visible (cutout). | Spotlight |
| FR3 | Next and Previous MUST call `onStep(step +- 1)`; the last step MUST show a finish control calling `onClose`. | Flow |
| FR4 | Escape and Skip MUST call `onClose`. | Dismissal |
| FR5 | A target that is gone MUST center the callout, never close the tour silently. | Robustness |

| State | Carried by | Painted by |
|---|---|---|
| open | `open` (and a non-empty `steps`) | callout, ring and backdrop shown |
| first/last step | `step`, `steps` | Previous hidden / Next hidden and Finish shown |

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
| Anchor ring | engine decoration | host node `tessera-overlay-ring` from `<Overlay ring>` |
| Backdrop | engine decoration | host scrim `tessera-overlay-scrim` with four `tessera-overlay-scrim-strip` nodes from `<Overlay cutout>` |

- **Attributes:** the callout `aria-label` is `label`; the step count is `aria-live="polite"`; a
  root wrapper `ttour-root` carries the component (display contents).
- **Tokens read:** surface-raised, border, on-surface, on-surface-muted, space-*, radius-*,
  shadow-floating-*. The ring and scrim colours are the OverlayHost spotlight defaults
  (`OverlaySpotlight::ring_color`/`scrim_color`); a theme does not restyle the host decorations yet.

## 7. Relationships

Uses `<Overlay>` (modal layer, `anchorId`, `ring`, `cutout`, `anchorFallback="center"`), Button and
`useAnnounce`; compare Dialog and Popover.

## 8. Verification map

- **Lowering/codegen:** `tests/unit/library_tour_tests.cpp` (ctest `library_tour_lowering`) lowers
  Tour.tsx with Button/Spinner and a demo page, validates, generates C++ and checks the modal
  Overlay's anchorId expression, fallback, ring/cutout fields, classes and announcement.
- **Headless runtime:** `tests/unit/library_tour_runtime_tests.cpp` (ctest
  `library_tour_runtime`) drives the generated TourDemo over TestApp/OverlayHost: record-list step
  text and count, Previous/Next/Finish/Skip/Escape callbacks, ring/cutout following target layout,
  the dialog role/name and the missing-target centred fallback.
- **Engine primitives:** `tests/unit/overlay_spotlight_tests.cpp` (ctest `overlay_spotlight`) covers
  stable-id anchoring, live retargeting, the missing-anchor fallback, the ring, the cutout scrim's
  four strips and pointer blocking, and anchor-press dismissal.
- **Lowering/validator rules:** `tests/unit/lowering_overlay_spotlight_tests.cpp` (ctest
  `lowering_overlay_spotlight`).

## 9. Current state

Implemented (#1616). The former blockers are resolved by the overlay primitives:

1. **Anchoring to a node of another component.** `<Overlay anchorId="...">` resolves the `id`
   element id of a node anywhere in the scene (skipping the host's layers), follows layout, scroll,
   resize and safe-area placement every frame, and retargets a live entry when the expression
   changes. Removed targets close by default; `anchorFallback="center"` keeps the entry open and
   centres it, and the stable id re-attaches when the node returns.
2. **A highlight ring over a foreign node.** `<Overlay ring>` draws the host
   `tessera-overlay-ring` around the expanded anchor bounds, following the target.
3. **A scrim with a cutout.** `<Overlay cutout>` turns the modal scrim into four strips around the
   target while the full-window wrapper still blocks pointer hits (the page stays inert).
4. **Steps as data.** Record-list `steps` with list indexing (ADR-134) reads the current step's
   `target`, `title` and `body`; an empty list draws no overlay.

Remaining limits (conservative readings, recorded for review): `step` is controlled (the caller
applies `onStep`); `ring`, `cutout`, `spotlightPadding` and `ringWidth` are literal Overlay props;
the ring and scrim colours are engine defaults (not theme tokens); the ring is rectangular with an
optional radius field in `OverlaySpotlight` (not exposed in TSX).

## 10. Decisions and open questions

- DEC1 (resolved): the stable-id anchor is the `<Overlay anchorId>` prop, not a `useAnchor` hook:
  anchor naming stays in the one overlay element and a record-list step can pass its `target`
  string directly.
- DEC2: a missing target is the placement's `anchorFallback` policy (`close` default, `center`
  opt-in), so the OverlayHost owns the rule and Tour passes `"center"` for FR5.
- DEC3: Tour does not approximate with a centred Dialog when a target is missing; the callout stays
  centred by the OverlayHost while the tour remains open.

# Lightbox

A component spec in the [template](_template.md) format (ADR-064 item 4). A Lightbox shows one item of a media set large over the page, with step controls, a caption and a counter. It builds on the modal contract of [Dialog](Dialog.md).

```text
component: Lightbox
family: Overlay
tier: 6
status: current
implementation: complete, packages/tessera-ui/Lightbox.tsx, lightbox.css
verified_by: [library_overlay_family]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `open`, `label`, `index`, `count`, `caption`, dismissal flags, `closeLabel`, `prevLabel`, `nextLabel`, `onClose`, `onPrev`, `onNext`, Children media | section 3 |
| Behavior | Controlled open in the modal layer; the caller owns the position | FR1 to FR5 |
| Dismissal | Escape, Back, scrim press, close button | FR3 |
| Accessibility | Region, named buttons, polite counter, arrow keys | AR1 to AR4 |
| Theming | `lightbox.css`, tokens only | section 6 |
| Compatibility | Part and prop names are API | AV1 |

## 2. Intent and ownership

Thumbnails need an enlarged view without a route change. It is not a Dialog: its body is media and its controls step through a set.

- **Owns:** the viewer layout, the step controls, the caption and the counter text.
- **Does not own:** the open state, the index and the media (the caller), the layer and focus (the host), zoom and pan (a media element's concern).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `open` | bool | required | The only input that opens or closes | n/a |
| `label` | string | required | Accessible name of the region | n/a |
| `index`, `count` | int | 1, 1 | 1-based position and set size | `index` outside 1..`count` hides the missing step button only |
| `caption` | string | empty | Caption text; empty draws none | n/a |
| `dismissOnEscape`, `dismissOnOutside` | bool | true, true | Dismissal flags | n/a |
| `closeLabel`, `prevLabel`, `nextLabel` | string | `"Close"`, `"Previous"`, `"Next"` | Button names | n/a |
| `onClose`, `onPrev`, `onNext` | `() => void` | none | The caller updates `open` and `index` | n/a |
| Children | media |  | The current item | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A Lightbox MUST be one `<Overlay layer="modal" side="center">`. | ADR-081 |
| FR2 | `open` MUST be the only input that opens or closes. | Controlled |
| FR3 | Escape, Back, a scrim press (unless disabled) and the close button MUST call `onClose`. | Dismissal |
| FR4 | The previous button and ArrowLeft MUST call `onPrev` only when `index > 1`; next and ArrowRight `onNext` only when `index < count`. No wrap-around. | Predictable ends |
| FR5 | The counter MUST be drawn only when `count > 1` and read `index / count`. | Orientation |

| State | Carried by | Painted by |
|---|---|---|
| closed | no host entry | nothing |
| open | modal entry | `tlbx` |
| first / last item | `index` | step button not drawn |

ORD1: ArrowLeft and ArrowRight act only while focus is inside the viewer (the host traps it). AV1: a theme may change colour, radius and sizes.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The content is a `region` named by `label`. | 4.1.2 |
| AR2 | Close, previous and next are focusable `button`s with names, at least `--control-height` square. | 2.5.8 |
| AR3 | The counter is a polite `status`, so a step is announced. | 4.1.3 |
| AR4 | Media MUST carry its own text alternative (an `Image` requires `alt`). | 1.1.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Viewer overlay | target (`tlbx`) |  |
| Media | target (`tlbx-media`, `tlbx-stage`) | Children slot |
| Close button | target (`tlbx-close`) |  |
| Previous button, Next button | target (`tlbx-prev`, `tlbx-next`) |  |
| Caption | target (`tlbx-caption`) |  |
| Counter | target (`tlbx-counter`) |  |

- **Tokens read:** surface-sunken/raised/hover, on-surface(-muted), radius-xl/full, focus-ring, space-3..4, control-height, font tokens.

## 7. Relationships

Composes `View`, `Text`; `KeyEvent`. Layer: the modal layer.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2 | `library_overlay_family` | open | Overlay kind or layer wrong |
| FR3 to FR5, AR1 to AR4 | `gallery_catalogue_runtime` (open, focus, Next, the last photo, Escape); the arrow keys are an evidence gap | first, middle, last | Step beyond the ends, counter wrong |

## 9. Current state

Implemented and shown on the gallery Overlays page (goldens `overlays_light` and `overlays_dark`), with a runtime check in `gallery_catalogue_runtime`. Gaps: media is not scaled to fit by this component (use `Image` `fit="contain"`); no swipe or zoom. The arrow keys of FR4 do not act yet: the handler is on the region, focus is on a button inside it, and key bindings are Target-only ([common-and-events](../jsx-intrinsics-v1/common-and-events.md), section 4).

## 10. Decisions and open questions

- DEC1: the caller passes the current item as Children rather than a list, because a component cannot index its Children.
- Open: swipe and pinch once a gesture hook exists.

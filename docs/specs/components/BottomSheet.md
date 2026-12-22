# BottomSheet

A component spec in the [template](_template.md) format (ADR-064 item 4). A BottomSheet is a touch-first panel that rises from the bottom window edge over a scrim. It shares the modal contract of [Dialog](Dialog.md).

```text
component: BottomSheet
family: Overlay
tier: 6
status: current
implementation: complete (drag-to-dismiss missing), packages/tessera-ui/BottomSheet.tsx, bottomsheet.css
verified_by: [library_overlay_family]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `open`, `label`, `size`, `dismissOnEscape`, `dismissOnOutside`, `handleLabel`, `onClose`, Children content | section 3 |
| Behavior | Controlled open in the modal layer against the bottom edge; host supplies scrim, inert base, focus trap, restore | FR1 to FR4 |
| Dismissal | Escape, Back, scrim press (default on), the handle button | FR3 |
| Accessibility | Region named by `label`; handle is a named button | AR1, AR2 |
| Theming | `bottomsheet.css`, tokens only | section 6 |
| Compatibility | Part and prop names are API | AV1 |

## 2. Intent and ownership

On a small window or a touch device a bottom edge panel is reachable by thumb and keeps the page visible above it. It is not a Dialog (centred, for decisions) or a [Drawer](Drawer.md) (side edge).

- **Owns:** the handle, the content slot and the height tier.
- **Does not own:** the open state (the caller), the layer, scrim, focus (the host), drag gestures (section 9). The host places the sheet inside the window's safe viewport (bars, cutout, IME, gesture zones and hinge); the sheet adds no second padding (see [safe-area-v1](../safe-area-v1.md)).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `open` | bool | required | The only input that opens or closes | n/a |
| `label` | string | required | Accessible name of the region | n/a |
| `size` | `auto`, `half`, `tall` | `auto` | Height tier (content, 50%, 85%) | Unknown class, content height |
| `dismissOnEscape`, `dismissOnOutside` | bool | true, true | Escape/Back and scrim dismissal | n/a |
| `handleLabel` | string | `"Close sheet"` | Name of the handle button; empty hides it | n/a |
| `onClose` | `() => void` | none | The caller sets `open` false | n/a |
| Children | content |  | Sheet content | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A BottomSheet MUST be one `<Overlay layer="modal" side="bottom">` with no anchor. | ADR-081 |
| FR2 | `open` MUST be the only input that opens or closes; a host dismissal MUST only call `onClose`. | Controlled |
| FR3 | Escape, Back, a scrim press (unless disabled) and the handle MUST call `onClose`. | Dismissal |
| FR4 | On open focus MUST move inside; on close it MUST return to the opener. | WCAG 2.4.3 |
| FR5 | A closed sheet MUST cost no layer node and no layout. | ADR-081 codegen slot |

| State | Carried by | Painted by |
|---|---|---|
| closed | no host entry | nothing |
| open | entry in the modal layer | `tbsh`, `tbsh-<size>` |
| focus-visible (handle) | engine | focus ring on `tbsh-handle` |

ORD1: as [Dialog](Dialog.md), a missing `onClose` leaves the dismissal a no-op. AV1: a theme may change colour, radius, shadow and animate the rise.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The content is a `region` named by `label`. | 4.1.2 |
| AR2 | The handle MUST be a focusable `button` named `handleLabel` (a drag-only handle would exclude keyboard users). | 2.1.1, 2.5.7 |
| AR3 | Focus MUST stay inside while open and Escape MUST leave. | 2.1.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tbsh-root` | target | Placeholder; draws nothing |
| `tbsh`, `tbsh-half`, `tbsh-tall` | target | The sheet panel |
| `tbsh-handle`, `tbsh-handle-bar` | target | Handle |
| `tbsh-content` | target | Content area |
| scrim | none (intentional) | Owned by the host |

- **Tokens read:** surface-raised, border, radius-xl/full, on-surface(-muted), focus-ring, space-2..5, shadow-floating-*, control-height-compact, font tokens.

## 7. Relationships

Composes `View`. Layer: the modal layer. Siblings: [Drawer](Drawer.md), [Dialog](Dialog.md).

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2, FR5 | `library_overlay_family` | closed, open | Overlay kind, side or `onDismiss` missing |
| FR3, FR4, AR1 to AR3 | Evidence gap: focus containment is unasserted; `gallery_catalogue_runtime` opens the sheet and closes it through its action | open | Focus escapes, Escape ignored |

## 9. Current state

Implemented and shown on the gallery Overlays page (goldens `overlays_light` and `overlays_dark`), with a runtime check in `gallery_catalogue_runtime`. Safe-area defaults come from `OverlayHost::place()` inside the host's safe viewport (issue #301). Gaps: drag-to-dismiss needs a pan gesture hook in TSX (not in the V1 subset).

## 10. Decisions and open questions

- DEC1: the handle is a button, not a gesture surface, so the sheet is operable without a pointer drag.
- Open: a gesture hook for drag and fling; snap points.

# Drawer

A component spec in the [template](_template.md) format (ADR-064 item 4). A Drawer is a [Dialog](Dialog.md) that sits against the start or end window edge. It shares the modal layer, focus and lifecycle contract of Dialog and states only the differences.

```text
component: Drawer
family: Overlay
tier: 6
status: current
implementation: complete, packages/tessera-ui/Drawer.tsx, drawer.css
verified_by: [library_overlay_family]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `open`, `title`, `side`, `size`, `dismissOnEscape`, `dismissOnOutside`, `closeLabel`, `onClose`, Children body | section 3 |
| Behavior | Controlled open in the modal layer against a window edge; the host supplies scrim, inert base, focus trap and restore | FR1 to FR4 |
| Dismissal | Escape, Back, scrim press (default on) and the close button call `onClose` | FR3, ORD1 |
| Accessibility | Region named by `title`, level-2 heading, named close button | AR1 to AR3 |
| Theming | `drawer.css`, theme tokens only | section 6 |
| Compatibility | Part and prop names are API; a size or side is never removed in a minor release | AV1 |

## 2. Intent and ownership

A Drawer holds secondary navigation, filters or a form beside the page without leaving it. It is not a short decision ([Dialog](Dialog.md)), a touch sheet ([BottomSheet](BottomSheet.md)) or a persistent side panel ([Sidebar](Sidebar.md)).

- **Owns:** the header (title and close), the body slot, the side and the width tier.
- **Does not own:** the open state (the caller), the layer, scrim, focus trap and restore (`OverlayHost`), the slide animation (a theme, see DEC2), colour and shadow (the theme), safe-area insets (`OverlayHost` placement keeps the panel inside the window's safe viewport).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `open` | bool | required | The only input that opens or closes | n/a |
| `title` | string | required | Visible heading and accessible name | n/a |
| `side` | `start`, `end` | `end` | Window edge (logical: start is the left edge in LTR); an expression read at open (ADR-100) | Runtime value outside the set keeps `bottom`; use `start`/`end` only |
| `size` | `sm`, `md`, `lg` | `md` | Width tier (25%, 40%, 60% of the window) | Unknown class, no width |
| `dismissOnEscape` | bool | true | Escape and Back dismiss | n/a |
| `dismissOnOutside` | bool | true | A scrim press dismisses (a Dialog defaults false) | n/a |
| `closeLabel` | string | `"Close"` | Name of the close button; empty hides it | n/a |
| `onClose` | `() => void` | none | The caller sets `open` false | n/a |
| Children | the body |  | Content under the header | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A Drawer MUST be one `<Overlay layer="modal" side={side}>` with no anchor, so it sits against a window edge. | ADR-081 |
| FR2 | `open` MUST be the only input that opens or closes; a host dismissal MUST only call `onClose`. | Controlled, ADR-081 decision 2 |
| FR3 | Escape, Back, a scrim press (unless `dismissOnOutside` is false) and the close button MUST call `onClose`. | Host dismissal plus explicit close |
| FR4 | On open focus MUST move inside; on close it MUST return to the opener. | Host behavior, WCAG 2.4.3 |
| FR5 | A closed Drawer MUST cost no layer node, no focus work and no layout. | ADR-081 codegen slot |

| State | Carried by | Painted by |
|---|---|---|
| closed | no host entry | nothing |
| open | entry in the modal layer | `tdrw`, `tdrw-<size>`, `tdrw-<side>` |
| focus-visible (close) | engine | focus ring on `tdrw-close` |

ORD1: a missing `onClose` leaves the host dismissal a no-op until `open` goes false and true again (ADR-081). AV1: a theme may change colour, radius, padding, shadow and add a slide animation; it may not change the layer, the regions or their order.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The content is a `region` named by `title` inside the host's modal root; the title is a level-2 `heading`. | 4.1.2, 1.3.1 |
| AR2 | The close control MUST be a focusable `button` named `closeLabel`, at least `--control-height-compact` square. | 2.5.8 |
| AR3 | Focus MUST stay inside while open and Escape MUST leave. | 2.1.2, 2.4.3 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tdrw-root` | target | Placeholder where the element is written; draws nothing |
| `tdrw`, `tdrw-sm`, `tdrw-md`, `tdrw-lg`, `tdrw-start`, `tdrw-end` | target | The panel and its tiers |
| `tdrw-header`, `tdrw-title`, `tdrw-close` | target | Header row |
| `tdrw-body` | target | Content area |
| scrim | none (intentional) | Owned by the host, not a part |

- **Tokens read:** surface-raised, border, border-width, radius-xl/md, on-surface(-muted), surface-hover, focus-ring, space-2..5, shadow-floating-*, control-height-compact, font and line-height tokens.

## 7. Relationships

Composes `View`, `Text`. Layer: the modal layer of `OverlayHost`. Siblings: [Dialog](Dialog.md), [BottomSheet](BottomSheet.md).

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2, FR5 | `library_overlay_family` | closed, open | Overlay kind, layer or `onDismiss` missing in the IR |
| FR3, FR4, AR1 to AR3 | `gallery_catalogue_runtime` (modal layer, focus inside, Escape); host half in `overlay_host`, `overlay_dismiss` | open | Base takes a hit, focus escapes, Escape ignored |

## 9. Current state

Implemented and shown on the gallery Overlays page (goldens `overlays_light` and `overlays_dark`), with a runtime check in `gallery_catalogue_runtime`. Safe-area defaults come from `OverlayHost::place()` inside the host's safe viewport (issue #301). The sizes are window units, so the panel spans the window (the overlay entry sizes to its content, where a percentage has nothing to resolve against). Gap: no slide animation (the host mounts the entry at once, see DEC2).

## 10. Decisions and open questions

- DEC1: `side` is `start` or `end` only; top and bottom edges are the [BottomSheet](BottomSheet.md).
- DEC2: no enter animation in V1, the overlay host has no transition hook; a theme may animate `tdrw` with `@keyframes`.
- Open: a width token set (shared with Dialog) and a named header-actions slot.

# HoverCard

A component spec in the [template](_template.md) format (ADR-064 item 4). A HoverCard previews related content beside a trigger while the pointer is over it or the trigger has keyboard focus. It sits between [Tooltip](Tooltip.md) (text only, no hits) and [Popover](Popover.md) (click, takes focus).

```text
component: HoverCard
family: Overlay
tier: 6
status: current
implementation: complete, packages/tessera-ui/HoverCard.tsx, hovercard.css
verified_by: [library_overlay_family]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `triggerLabel`, `side`, `align`, `actionLabel`, `onAction`, Children body | section 3 |
| Behavior | Shows on pointer enter or focus of the trigger; stays while over the trigger, card or aim triangle across the gap (issue #1890); overlay layer, no focus move | FR1 to FR4 |
| Dismissal | Pointer leave, blur, Escape, outside press | FR3 |
| Accessibility | Trigger is a named button described by the card; the card is a group | AR1 to AR3 |
| Theming | `hovercard.css`, tokens only | section 6 |
| Compatibility | Part and prop names are API | AV1 |

## 2. Intent and ownership

A profile or link preview should not need a click. Because it is hover-driven it is supplementary: everything in it must be reachable another way.

- **Owns:** the trigger, the visibility state and the card layout.
- **Does not own:** the layer and placement (the host), the content (the caller), an open delay (no TSX timer, DEC1).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `triggerLabel` | string | required | Visible trigger text and accessible name | n/a |
| `side` | `top`, `bottom`, `start`, `end` | `bottom` | Preferred side; the host flips if it does not fit (ADR-100) | Runtime value outside the set keeps `bottom` |
| `align` | `start`, `center`, `end` | `start` | Cross-axis alignment | As `side` |
| `actionLabel` | string | empty | One action button; empty draws none | n/a |
| `onAction` | `() => void` | none | Action callback | n/a |
| Children | card body |  | Content of the card | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A HoverCard MUST be one `<Overlay layer="overlay" anchor={trigger} focus="none">`. | Never takes focus |
| FR2 | The card MUST show while the pointer is over the trigger or the card, while the pointer moves across the anchor-to-card gap inside the `useMenuAim` triangle, and while the trigger is focused. | Keyboard parity (WCAG 1.4.13) |
| FR3 | Escape, an outside press and pointer or focus leave MUST hide it; leaving the trigger into the gap does not hide it until the pointer leaves the aim triangle (no unmount across the gap). | Dismissible, hoverable, persistent (1.4.13) |
| FR4 | The action MUST call `onAction`; a missing callback is a no-op. | Caller owns meaning |

| State | Carried by | Painted by |
|---|---|---|
| closed | `thc-closed` | nothing |
| open | `thc-open`, entry in the overlay layer | `thc-card` fade-in |
| focus-visible (trigger, action) | engine | focus ring |

ORD1 (resolved by issue #1890): leaving the trigger and entering the card are two events and the engine delivers leave before enter; `useMenuAim(trigger, card)` keeps the card mounted across the gap while the pointer stays in the triangle from the last trigger sample to the two near card corners. A pointer outside the triangle still leaves immediately. AV1: a theme may change the fade and the card chrome.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The trigger is a focusable `button` named `triggerLabel` with `aria-describedby` naming the card. | 4.1.2 |
| AR2 | The card MUST NOT be the only way to reach its content. | 1.4.13 |
| AR3 | The action is a focusable `button` named `actionLabel`; the card takes no focus on open. | 2.1.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Trigger | target (`thc-trigger`) |  |
| Card | target (`thc-card`) |  |
| Body | target (`thc-body`) |  |
| Actions | target (`thc-actions`, `thc-action`) |  |

- **Tokens read:** accent, surface-raised, surface-hover, border, radius-sm/md/lg, on-surface, focus-ring, space-1..3, shadow-floating-*, motion-normal, control-height-compact.

## 7. Relationships

Composes `View`, `Text`; hooks `useId`, `useRef`, `useState`, `useEffect`, `useMenuAim`. Layer: overlay layer, `focus="none"`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 | `library_overlay_family` | closed, open | Layer, anchor or focus literal wrong |
| FR2 to FR4, AR1 to AR3 | Evidence gap: `gallery_catalogue_runtime` covers hover and reaching the action, not the slow gap travel; geometry and state in `use_menu_aim`; `library_overlay_family` lowers the hook and refs | hover, focus, gap travel | Card flickers across the gap, focus stolen |

## 9. Current state

Implemented and shown on the gallery Overlays page (goldens `overlays_light` and `overlays_dark`), with a runtime check in `gallery_catalogue_runtime`. Issue #1890 resolved ORD1 with `useMenuAim`: the anchor-to-card gap is covered by the aim triangle and the card only unmounts outside it, on Escape/outside press, or when focus leaves with neither box hovered. Gaps: no open delay; no touch fallback (a touch device has no hover; use [Popover](Popover.md) there).

## 10. Decisions and open questions

- DEC1: no open delay because V1 TSX has no timer; the stylesheet fade is the only delay.
- Resolved by issue #1890: the anchor-to-content grace period is the `useMenuAim` triangle, not a host timer.

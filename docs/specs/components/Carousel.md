# Carousel

The horizontal scrolling rail of the Container family, against the [template](_template.md). Catalogue row: [container.md](../../design/component-catalogue/container.md) (Scroll container; Items; Fade edges; Navigation buttons).

```text
---
component: Carousel
family: Container
tier: 2
status: draft
implementation: partial, packages/tessera-ui/Carousel.tsx, carousel.css (scroll rail only; navigation buttons and fade edges blocked)
verified_by: [library_action_container]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `children` (the items) | section 3 |
| Behavior | A horizontal `Scroll` rail; the engine owns drag, wheel and keys | FR1, FR2 |
| Accessibility | `group` named by `label` | AR1 |
| Theming | Targets `tcar`, `tcar-scroll`, `items` | section 6 |
| Compatibility | Part names are API | AV1 |

## 2. Intent and ownership

A row of cards or images wider than its box. The rail scrolls; the catalogue's previous/next buttons and edge fades are the blocked part.

- **Owns:** the group name and the item row.
- **Does not own:** scrolling (the engine's `Scroll`), item content, and paging.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Name of the group | Compile error when missing |
| `children` | `Children` | required | The items | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The items MUST sit in one row inside a `Scroll axis="x"` and MUST NOT shrink. | They overflow into the scroll box. |
| FR2 | The component MUST NOT implement its own scroll offset. | The engine owns it ([ScrollableArea](ScrollableArea.md)). |
| AV1 | A theme may change gap and padding, not the axis. | Look only. |
| PR1 | Two nodes plus the scroll box; no per-frame work. | Engine-driven. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tcar` | `base` |

No precedence rules.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | A `group` named by `label`; the scroll box is focusable so arrow keys scroll it. | 2.1.1, 4.1.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tcar` | target | The group. |
| `tcar-scroll` | target | The scroll box. |
| `items` | target | The item row (`::part(items)`). |
| Navigation buttons | none (reason: unsettled) | Blocked, section 9. |
| Fade edges | none (reason: unsettled) | Blocked, section 9. |

- **Attributes:** `role="group"`, `aria-label`.
- **Variables:** none (the look reads role tokens only).
- **Theme keys:** `base`, `base`.
- **Tokens read:** `--space-*`, typography tokens.

## 7. Relationships

Composes the `Scroll` intrinsic. Family: Container. No hooks.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2, AR1 | `library_action_container` | static | wrong axis |
| Nav buttons, fades | Evidence gap: blocked on scroll-offset API | n/a | n/a |

## 9. Current state

**Blocked part.** Navigation buttons need a programmatic `scroll_to` and fade edges need the live scroll offset from TSX. `scroll_to` is developer C++ only in V1 (jsx-intrinsics-v1 elements-other, react-compat decision 6: no ref methods; `useScrollableArea` unimplemented, ScrollableArea.md section 9). `onScroll` reports offsets but cannot drive a scroll back. Unblock by exposing `scroll_to` through a hook or ref method.

## 10. Decisions and open questions

- **DEC1:** ship the rail now, do not fake paging with state.
- **Open:** the hook shape (`useScrollTo`) for navigation buttons.

# Carousel

The horizontal scrolling rail of the Container family, against the [template](_template.md). Catalogue row: [container.md](../../design/component-catalogue/container.md) (Scroll container; Items; Fade edges; Navigation buttons).

```text
---
component: Carousel
family: Container
tier: 2
status: draft
implementation: packages/tessera-ui/Carousel.tsx, carousel.css (scroll rail, previous/next navigation and fade edges; issue #1617)
verified_by: [library_action_container, ref_scroll]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `children` (the items) | section 3 |
| Behavior | A horizontal `Scroll` rail; the engine owns drag, wheel and keys; previous/next page by one viewport through the ref's `scrollBy`; fade edges mark where more content waits | FR1, FR2, FR3, FR4 |
| Accessibility | `group` named by `label`; nav buttons named "Previous"/"Next", disabled at the edges | AR1, AR2 |
| Theming | Targets `tcar`, `tcar-scroll`, `items`, `tcar-nav-prev`, `tcar-nav-next`, `tcar-fade-start`, `tcar-fade-end` | section 6 |
| Compatibility | Part names are API | AV1 |

## 2. Intent and ownership

A row of cards or images wider than its box. The rail scrolls; the catalogue's previous/next buttons page it by one viewport and the fade edges show where more content waits (issue #1617).

- **Owns:** the group name, the item row, the nav buttons and the fade edges.
- **Does not own:** scrolling mechanics (the engine's `Scroll`), item content, and page dots (the item count and width are the caller's). It mirrors no scroll offset of its own: the edge state comes from the `Scroll`'s `onScroll` payload.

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
| FR3 | Previous/Next MUST page by one viewport width through the Scroll ref's `scrollBy` (so `scroll-behavior` and reduced motion apply) and MUST disable at their edge. | One viewport is the rail's page; the engine owns the easing. |
| FR4 | A fade edge MUST show only where more content waits on that side and MUST be decorative (`aria-hidden`, no pointer input). | State is not color alone; the fades never block the rail. |
| AV1 | A theme may change gap and padding, not the axis. | Look only. |
| PR1 | The group, the scroll box, two nav buttons and two fades; no per-frame work. | Engine-driven; edge state changes only on `onScroll`. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tcar` | `base` |
| at start / at end | `tcar-nav-disabled` on the spent button, `tcar-fade-off` on the spent fade | `carousel.css` |

No precedence rules.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | A `group` named by `label`; the scroll box is focusable so arrow keys scroll it. | 2.1.1, 4.1.2 |
| AR2 | The nav buttons are `button`s named "Previous"/"Next", Tab stops in order, disabled at their edge (state is not color alone). | 2.1.1, 4.1.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tcar` | target | The group; the positioned ancestor the nav buttons and fades sit over. |
| `tcar-scroll` | target | The scroll box. |
| `items` | target | The item row (`::part(items)`). |
| `tcar-nav-prev` | target | The "Previous" button (`tcar-nav-disabled` at the start edge). |
| `tcar-nav-next` | target | The "Next" button (`tcar-nav-disabled` at the end edge). |
| `tcar-fade-start` | target | The start fade (`tcar-fade-off` while at the start). |
| `tcar-fade-end` | target | The end fade (`tcar-fade-off` while at the end). |

- **Attributes:** `role="group"`, `aria-label`; buttons `role="button"`, `aria-label`, `aria-disabled`.
- **Variables:** none (the look reads role tokens only).
- **Theme keys:** `base`, `base`.
- **Tokens read:** `--space-*`, `--surface*`, `--border*`, `--radius-md`, `--control-height`, typography tokens.

## 7. Relationships

Composes the `Scroll` intrinsic. Family: Container. No hooks.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2, AR1 | `library_action_container` | static | wrong axis |
| FR3, FR4, AR2 | `library_action_container` (lowers, validates, generates; classes styled) + `ref_scroll` (the engine half) | static | nav/fade classes unstyled, or `scrollBy` not generated |

## 9. Current state

Implemented (issue #1617): the ref's `scrollBy` pages by one viewport and the `Scroll`'s `onScroll` payload (`offsetX`, `viewportWidth`, `contentWidth`) drives the edge state, so the nav buttons disable at the edges and each fade shows only where more content waits. Before the first `onScroll` the component assumes the start edge only, so a rail whose content fits shows an enabled "Next" until the first scroll event; this is accepted rather than measured speculatively. Page dots stay caller state.

## 10. Decisions and open questions

- **DEC1:** ship the rail now, do not fake paging with state.
- **DEC2:** page through the ref method (`scrollBy`), not a hook: the arguments ride the existing ref-action path (as `scrollIntoView` does), so `scroll-behavior` and reduced motion come from the engine (issue #1617).
- **Open:** page dots, once a caller asks for them.

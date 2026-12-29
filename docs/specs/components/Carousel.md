# Carousel

The horizontal scrolling rail of the Container family, against the [template](_template.md). Catalogue row: [container.md](../../design/component-catalogue/container.md) (Scroll container; Items; Fade edges; Navigation buttons).

```text
---
component: Carousel
family: Container
tier: 2
status: draft
implementation: packages/tessera-ui/Carousel.tsx, carousel.css (scroll rail, previous/next navigation, fade edges and PageControl page dots; issue #1617)
verified_by: [library_action_container, ref_scroll, library_carousel_lowering, library_carousel_runtime]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `pageCount?`, `children` (the items) | section 3 |
| Behavior | A horizontal `Scroll` rail; the engine owns drag, wheel and keys; previous/next page by one viewport through the ref's `scrollBy`; fade edges mark where more content waits; optional page dots (`pageCount`) are a `PageControl` driven by the live offset | FR1, FR2, FR3, FR4, FR5 |
| Accessibility | `group` named by `label`; nav buttons named "Previous"/"Next", disabled at the edges; dots are a named `PageControl` group | AR1, AR2, AR3 |
| Theming | Targets `tcar`, `tcar-rail`, `tcar-scroll`, `items`, `tcar-nav-prev`, `tcar-nav-next`, `tcar-fade-start`, `tcar-fade-end`, `tcar-dots` | section 6 |
| Compatibility | Part names are API | AV1 |

## 2. Intent and ownership

A row of cards or images wider than its box. The rail scrolls; the catalogue's previous/next buttons page it by one viewport and the fade edges show where more content waits (issue #1617).

- **Owns:** the group name, the item row, the nav buttons and the fade edges.
- **Does not own:** scrolling mechanics (the engine's `Scroll`) or item content. It mirrors no scroll offset of its own: the edge state and the active dot come from the `Scroll`'s live `onScroll` payload (and the viewport width from `useElementSize`, so the first press before any scroll has a real step). The caller supplies `pageCount` because the component has one Children slot and cannot count items; without it no dots render.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Name of the group | Compile error when missing |
| `pageCount` | int | 0 | Number of pages for the optional dots; 1 to 9, 0 draws none | Clamped to 0..9 |
| `children` | `Children` | required | The items | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The items MUST sit in one row inside a `Scroll axis="x"` and MUST NOT shrink. | They overflow into the scroll box. |
| FR2 | The component MUST NOT implement its own scroll offset. | The engine owns it ([ScrollableArea](ScrollableArea.md)). |
| FR3 | Previous/Next MUST page by one viewport width through the Scroll ref's `scrollBy` (so `scroll-behavior` and reduced motion apply) and MUST disable at their edge. | One viewport is the rail's page; the engine owns the easing. |
| FR4 | A fade edge MUST show only where more content waits on that side and MUST be decorative (`aria-hidden`, no pointer input). | State is not color alone; the fades never block the rail. |
| FR5 | With `pageCount > 0`, the component MUST render a `PageControl` named `<label> pages`, its current dot the page the live offset sits on (`floor(offsetX / viewportWidth) + 1`, clamped), and a dot activation MUST scroll to `(page - 1) * viewportWidth` through the ref's `scrollTo`. State MUST be written only when the page index, width or edge changes, so scrolling within a page causes no re-render. | Offset stays engine-owned; dots reflect the same truth without a per-frame copy. |
| AV1 | A theme may change gap and padding, not the axis. | Look only. |
| PR1 | The group, the scroll box, two nav buttons, two fades and (with `pageCount`) a `PageControl`; no per-frame work. | Engine-driven; edge and page state change only on `onScroll` when derived values move. |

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
| AR3 | The dots are a `PageControl` group with one `button` per page named "Page n of count", the current one `aria-current="page"` and never re-firing `onSelect`. | 4.1.2, 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tcar` | target | The group. |
| `tcar-rail` | target | The positioned box around the scroll box, the nav buttons and the fades; the dots are outside it, so the buttons centre on the slides. |
| `tcar-scroll` | target | The scroll box. |
| `items` | target | The item row (`::part(items)`). |
| `tcar-nav-prev` | target | The "Previous" button (`tcar-nav-disabled` at the start edge). |
| `tcar-nav-next` | target | The "Next" button (`tcar-nav-disabled` at the end edge). |
| `tcar-fade-start` | target | The start fade (`tcar-fade-off` while at the start). |
| `tcar-fade-end` | target | The end fade (`tcar-fade-off` while at the end). |
| `tcar-dots` | target | The centered page-dot row holding the `PageControl` (`PageControl`/`PageControlDot` keep their own `tpc*` parts). |

- **Attributes:** `role="group"`, `aria-label`; buttons `role="button"`, `aria-label`, `aria-disabled`.
- **Variables:** none (the look reads role tokens only).
- **Theme keys:** `base`, `base`.
- **Tokens read:** `--space-*`, `--surface*`, `--border*`, `--radius-md`, `--control-height`, typography tokens.

## 7. Relationships

Composes the `Scroll` intrinsic and, with `pageCount`, `PageControl`. Hooks: `useElementSize(scrollerRef)` reads the viewport width from the last layout pass, so the first press pages by a real width before any `onScroll`. Family: Container.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2, AR1 | `library_action_container` | static | wrong axis |
| FR3, FR4, AR2 | `library_action_container` (lowers, validates, generates; classes styled) + `ref_scroll` (the engine half) | static | nav/fade classes unstyled, or `scrollBy` not generated |
| FR5, AR3 | `library_carousel_lowering` + `library_carousel_runtime` | rest, paging, at the edges, dot jump | dots missing or stale, or `useElementSize`/`scrollTo` not wired |

## 9. Current state

Implemented (issue #1617): the ref's `scrollBy` pages by one viewport and the `Scroll`'s `onScroll` payload (`offsetX`, `viewportWidth`, `contentWidth`) drives the edge state, so the nav buttons disable at the edges and each fade shows only where more content waits. The viewport width comes from `useElementSize(scrollerRef)` as well, so a press before the first scroll pages by the real laid-out width. With `pageCount` (1 to 9), a `PageControl` below the rail shows the active page derived from the live offset; a dot calls `scrollTo`. The onScroll handler writes state only when a derived value changes (equality-guarded), so scrolling within one page does not dirty the component. Before the first scroll or layout the component assumes the start edge only; a rail whose content fits shows an enabled "Next" until the first scroll event, accepted rather than measured speculatively.

## 10. Decisions and open questions

- **DEC1:** ship the rail now, do not fake paging with state.
- **DEC2:** page through the ref method (`scrollBy`), not a hook: the arguments ride the existing ref-action path (as `scrollIntoView` does), so `scroll-behavior` and reduced motion come from the engine (issue #1617).
- **DEC3:** page dots are optional (`pageCount`, 1 to 9) and reuse `PageControl`; the caller supplies the count because the one-Slot component cannot count its children, and `PageControl`'s nine-dot limit stays the page-control contract. More than nine pages needs the PageControl windowed form (its own open item), not a Carousel-specific copy.

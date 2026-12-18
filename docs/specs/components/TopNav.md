---
component: TopNav
family: Navigation
tier: 3
status: current
implementation: packages/tessera-ui/TopNav.tsx, TopNavItem.tsx, TopNavFlex.tsx, top-nav.css; automatic More menu via the items path (issue #1654); scroll-spy by composition (ScrollSpy.tsx, issue #1653)
verified_by: [library_scrollspy_runtime, library_scrollspy_lowering, library_topnav_runtime, library_topnav_lowering]
---

# TopNav

A horizontal bar with the product (icon and name), destination items, a flexible area and trailing controls.

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `TopNav{label, productName, productIcon, onProduct}`, `TopNavItem{label, icon, selected, disabled, onSelect}`, `TopNavFlex{}` | section 3 |
| Behavior | Controlled, no internal state | FR1 to FR3 |
| Accessibility | `navigation` landmark; items are `button`s with `aria-current` | AR1 to AR3 |
| Theming | `top-nav.css`, theme tokens only | section 6 |
| Compatibility | Part and prop names are API | AV1 |

## 2. Intent and ownership

The primary navigation of a desktop-width page. Small widths switch to MobileNav (the page decides).

- **Owns:** the row layout, the product block, item looks and the flex gap.
- **Does not own:** the selected item (the caller), routing, the More menu (see section 9), the trailing controls (the caller).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Landmark name | n/a |
| `productName` | string | empty | Product text; empty draws none | n/a |
| `productIcon` | `<set>:<name>` | empty | Product icon; empty draws none | Unknown name draws nothing |
| `onProduct` | `() => void` | none | Called when the product is activated | n/a |
| Children | items, `TopNavFlex`, controls |  | Bar content in order | n/a |
| item `label`, `icon`, `selected`, `disabled`, `onSelect` | string, icon, bool, bool, `() => void` | required, empty, false, false, required | Destination | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | An item activation MUST call `onSelect` once; a disabled item MUST NOT. | Disabled contract |
| FR2 | `TopNavFlex` MUST take the free width so later children sit at the end. | Flex area |
| FR3 | The product block MUST draw only when `productName` or `productIcon` is set. | Optional part |

| State | Carried by | Painted by |
|---|---|---|
| selected | `aria-current="page"`, `ttni-on` | accent, weight, underline |
| disabled | `aria-disabled`, `ttni-disabled` | `--opacity-disabled` |
| focus-visible | `:focus-visible` | focus ring |


## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The bar MUST be a `navigation` landmark named by `label`. | 1.3.1, 2.4.1 |
| AR2 | Each item and the product MUST be a focusable `button` named by its label; `aria-current` on the selected item. | 4.1.2 |
| AR3 | The selected state MUST not be color alone (weight and underline). | 1.4.1 |

Keyboard: Tab through the product and items in order; Enter and Space activate.

## 6. Anatomy, parts and theming

Parts are the catalogue anatomy ([navigation.md](../../design/component-catalogue/navigation.md)) mapped as in
[ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) item 4, written as the node classes the
stylesheet reaches (the library's convention today, see [Breadcrumb](Breadcrumb.md)).

| Part | Mapping | Notes |
|---|---|---|
| Product icon and name | target | `ttn-product`, `ttn-product-icon`, `ttn-product-name` |
| Navigation items | target | `ttn-items`, `ttni`, `ttni-icon`, `ttni-label` |
| More menu | delegatesTo | Menu owned by the bar in the data-driven path (section 9); a caller-composed trailing `Menu` in the `children` form |
| Flex area | target | `ttn-flex` (`TopNavFlex`) |

- **Attributes:** `role="navigation"`, `role="button"`, `aria-label`, `aria-current`, `aria-disabled`.
- **Tokens read:** surface-raised, surface-sunken, surface-hover, surface-pressed, border, on-surface, on-surface-muted, accent, focus-ring, space-*, control-height(-compact), control-padding-x-compact, radius-*, font tokens. size-app-bar, font-weight-semibold.

## 7. Relationships

Uses Icon; composes with Menu and NavHeadingMenu as children. Hook note: `useOverflow` runs on the page.

## 8. Verification map

Headless expectations in `packages/tessera-ui/_registration/TopNav.txt` cover FR1 to FR3 and AR1 to AR3; the scroll-spy composition is covered by `library_scrollspy_runtime`.

## 9. Current state

The automatic More menu landed as a data-driven path (issue #1654), because a component has one Slot and cannot move slot children into a second container (component-model-v1.md section 1: one Slot, no duplicate `{children}`): pass `items` (the labels, in order) and `onSelect(index)` (1-based), and the bar measures its items row with `useOverflow` (`moreReserved`, default 72, and `moreGap`, default 4), rendering only the leading items that fit and carrying the rest in its own `Menu` (`align="end"`, so the popup anchors to the end edge in LTR and RTL). Past the cut, items stay in the row with `visibility: hidden` (`TopNavItem`'s `hidden`) so the measurement walk keeps stable widths while paint, hit testing, focus and the accessibility tree skip them. `selectedItem` (1-based, 0 is none) marks the inline item and, when the selected destination sits in the menu, the trigger reads `<moreLabel>: <its label>` so the current page is never invisible. The boundary is pinned: an item fits when its width plus the gaps before it fits the row width minus `moreReserved`; at exactly that width it stays inline, one pixel narrower it moves to the menu. The `children` form keeps working untouched: `items` is only consulted when non-empty, and a caller who composes `TopNavItem`s with a trailing hand-made `Menu` gets the classic bar. The scroll-spy landed as a caller composition (`ScrollSpy.tsx`, issue #1653): the page's `onScroll` offsets mark the section in view and selection scrolls with the ref's `scrollTo` (issue #1617); its nav maps `sectionIds` through the list loop, so no fixed section cap applies. Deliberately no library hook.

## 10. Decisions and open questions

- DEC1: `TopNavFlex` is a child component because the subset has one Slot and no second slot for trailing actions.

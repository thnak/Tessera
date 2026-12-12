---
component: TopNav
family: Navigation
tier: 3
status: current
implementation: partial; TopNav itself is implemented and verified (packages/tessera-ui/TopNav.tsx, TopNavItem.tsx, TopNavFlex.tsx, top-nav.css); the automatic More menu is TopNavOverflow below and scroll-spy is by composition (ScrollSpy.tsx, issue #1653)
verified_by: [packages/tessera-ui/_registration/TopNav.txt, packages/tessera-ui/_registration/TopNavOverflow.txt, tests/unit/library_topnav_overflow_runtime_tests.cpp, library_scrollspy_runtime, library_scrollspy_lowering]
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
| disabled | `aria-disabled`, `ttni-disabled` | opacity |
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
| More menu | delegatesTo | Menu, composed by the caller as the last child, or automatically by `TopNavOverflow` (section 9) |
| Flex area | target | `ttn-flex` (`TopNavFlex`) |

- **Attributes:** `role="navigation"`, `role="button"`, `aria-label`, `aria-current`, `aria-disabled`.
- **Tokens read:** surface-raised, surface-sunken, surface-hover, surface-pressed, border, on-surface, on-surface-muted, accent, focus-ring, space-*, control-height(-compact), control-padding-x-compact, radius-*, font tokens. size-app-bar, font-weight-semibold.

## 7. Relationships

Uses Icon; composes with Menu and NavHeadingMenu as children. Hook note: `useOverflow` runs on the page.

`TopNavOverflow` (section 9) composes TopNav, TopNavItem, Menu and MenuItem and owns the
`useOverflow` measurement internally, so the page does not run the hook itself when it uses the
automatic composition.

## 8. Verification map

The headless expectations are registered in `packages/tessera-ui/_registration/TopNav.txt`
(FR1 to FR3, AR1 to AR3) and `packages/tessera-ui/_registration/TopNavOverflow.txt`; the runtime
proof is `tests/unit/library_topnav_overflow_runtime_tests.cpp` (the settled cut, visible picks,
and selecting a hidden destination through the More menu) supported by the `overflow` engine
suite and the lowering goldens under `tests/golden/codegen/topnav_overflow/`. The scroll-spy
composition is covered by `library_scrollspy_runtime`.

## 9. Current state

`TopNav` stays stateless and slot-based; it does not move slot children into a second container
(component-model-v1.md section 1: one Slot, no duplicate `{children}`). The automatic More menu
is therefore the caller-composed `TopNavOverflow` (issue #1654): it owns the measured row, renders
the destinations that fit as `TopNavItem`s and the rest as `MenuItem`s inside a `Menu` named by
`moreLabel`, with the trigger as a flex sibling outside the measured row so flex excludes its
width. Selection is internal state with a payload-free `onSelect` (a callback prop takes no
`string` parameter), and a controlled `selectedIndex` wins while it names a destination. The
scroll-spy landed as a caller composition (`ScrollSpy.tsx`, issue #1653): the page's `onScroll`
offsets mark the section in view and selection scrolls with the ref's `scrollTo` (issue #1617),
deliberately with no library hook.

## 10. Decisions and open questions

- DEC1: `TopNavFlex` is a child component because the subset has one Slot and no second slot for trailing actions.

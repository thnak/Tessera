---
component: Outline
family: Navigation
tier: 3
status: current
implementation: packages/tessera-ui/Outline.tsx, OutlineItem.tsx, outline.css; scroll-spy by composition (ScrollSpy.tsx, issue #1653)
verified_by: [library_scrollspy_runtime, library_scrollspy_lowering]
---

# Outline

An in-page table of contents: heading links beside an indicator track, the active heading marked.

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `Outline{label}`, `OutlineItem{label, level, active, onSelect}` | section 3 |
| Behavior | Controlled, no internal state; the caller sets the active item | FR1, FR2 |
| Accessibility | `navigation` landmark; `link` items with `aria-current="location"` | AR1, AR2 |
| Theming | `outline.css`, theme tokens only | section 6 |
| Compatibility | Part and prop names are API | AV1 |

## 2. Intent and ownership

Shows the structure of a long page and where the reader is. It does not scroll the page: the caller scrolls in `onSelect` and reports the active heading.

- **Owns:** the track, the level indents, the active indicator.
- **Does not own:** the active heading (the caller), scrolling and scroll observation, the heading list (the caller writes one item per heading).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Landmark name | n/a |
| item `label` | string | required | Heading text and accessible name | n/a |
| item `level` | 1 to 3 | 1 | Indent under the parent heading | Clamped to 1..3 |
| item `active` | bool | false | The heading being read; draws the indicator | n/a |
| item `onSelect` | `() => void` | required | Called on click, Enter, Space | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | An activation MUST call `onSelect` once. | Navigation |
| FR2 | Only an item with `active` MUST draw `tol-indicator` and report `aria-current="location"`. | State |
| FR3 | `level` MUST indent by one step per level and clamp to 1..3. | Hierarchy |

| State | Carried by | Painted by |
|---|---|---|
| active | `aria-current="location"`, `tol-on`, indicator node | accent label, weight, bar |
| focus-visible | `:focus-visible` | focus ring |


## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The root MUST be a `navigation` landmark named by `label`. | 1.3.1, 2.4.1 |
| AR2 | Each item MUST be a focusable `link` named by `label`; the indicator MUST be `aria-hidden` and the state MUST not be color alone. | 4.1.2, 1.4.1 |

Keyboard: Tab through items in order; Enter and Space follow.

## 6. Anatomy, parts and theming

Parts are the catalogue anatomy ([navigation.md](../../design/component-catalogue/navigation.md)) mapped as in
[ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) item 4, written as the node classes the
stylesheet reaches (the library's convention today, see [Breadcrumb](Breadcrumb.md)).

| Part | Mapping | Notes |
|---|---|---|
| Outline | target | `tol` |
| Indicator track | target | `tol-track` |
| Heading link | target | `tol-link`, `tol-level-n`, `tol-on`/`-off` |
| Label | target | `tol-label` |
| Active indicator | target | `tol-indicator` |

- **Attributes:** `role="navigation"`, `role="link"`, `aria-label`, `aria-current`.
- **Tokens read:** surface-raised, surface-sunken, surface-hover, surface-pressed, border, on-surface, on-surface-muted, accent, focus-ring, space-*, control-height(-compact), control-padding-x-compact, radius-*, font tokens. font-weight-semibold, border.

## 7. Relationships

No other components; no hooks. Pairs with a scroll position the caller reads.

## 8. Verification map

Headless expectations in `packages/tessera-ui/_registration/Outline.txt` cover FR1 to FR3 and AR1 to AR2; the scroll-spy composition is covered by `library_scrollspy_runtime` (live offset drives the active item, click scrolls to the section).

## 9. Current state

Implemented. The scroll-spy is a caller composition, not component state: `ScrollSpy.tsx` (issue #1653) owns the `Scroll` box, reads each `onScroll` event's live offsets, marks the active item, and scrolls to the section offset on selection through the ref (`scrollTo`, issue #1617). The nav maps `sectionIds` through the list loop, so any number of sections renders (not the earlier fixed 0..7 index state). Deliberately no library hook and no engine primitive: `Outline` itself stays controlled, exactly as section 2 owns it.

## 10. Decisions and open questions

- DEC1: the indicator is a child of the active link, positioned on the track edge, so it needs no measurement.

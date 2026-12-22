# TwoPane

The foldable two-region layout of the Instrument library (issue #301,
[safe-area-v1](../safe-area-v1.md) section 4), written against the [template](_template.md) and
[ADR-074](../../../decisions/ADR-074-stylesheet-environment-w3c-names-and-tessera-prefix.md). It places one pane on each
side of a separating fold or hinge, and stacks the panes in one column on a flat screen.

```text
component: TwoPane
family: Layout
tier: 3
status: draft
implementation: complete (packages/tessera-ui/TwoPane.tsx, two-pane.css)
verified_by: [library_layout_utility, library_slots, library_two_pane_runtime]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `first`, `second` (`ReactNode` named slots, ADR-131) | section 3 |
| Behavior | One column when unfolded; side by side across a vertical hinge, top and bottom across a horizontal hinge | FR1 to FR4 |
| Accessibility | No role and no tab stop of its own; the panes keep the caller's content and semantics | AR1 |
| Theming | No colours; the panes inherit the theme | section 6 |
| Compatibility | New pane props are additive; a missing slot draws nothing | FR4, AV1 |

## 2. Intent and ownership

On a book-style foldable a list and its detail belong on the two displays; on a tabletop device
the content and its controls belong above and below the hinge. TwoPane gives those two regions one
layout without the page testing `FoldInfo` or matching media queries itself.

- **Owns:** the two panes, which one takes each viewport segment, and the empty hinge band.
- **Does not own:** the content of either pane (the caller), the fold data (HAL `FoldInfo`, the
  host's `@media` and `env()` answers, ADR-074), or the safe-area insets.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `first` | `ReactNode` named slot | absent | Content in the first segment (the start/left or top side) | A string is a compile error; wrap it in `Text` |
| `second` | `ReactNode` named slot | absent | Content in the second segment (the end/right or bottom side) | Same |

The component has no `children` slot: use [Layout](Layout.md) or a `View` when one region is
enough.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | With no separating fold (flat, continuous, or a window with one segment), the panes MUST stack in one column and share the height equally. | A phone or unfolded screen has no hinge to split around |
| FR2 | With `@media (horizontal-viewport-segments: 2)` (a vertical hinge, book mode), the panes MUST sit side by side with `width` equal to `env(viewport-segment-width 0 0)` and `env(viewport-segment-width 1 0)`, and the hinge band between them left empty. | Content must not span the hinge |
| FR3 | With `@media (vertical-viewport-segments: 2)` (a horizontal hinge, tabletop mode), the panes MUST sit top and bottom with `height` equal to `env(viewport-segment-height 0 0)` and `env(viewport-segment-height 0 1)`, and the hinge band between them left empty. | Content must not span the hinge |
| FR4 | An absent slot MUST draw nothing; when only one pane is present, it takes the available space in the single-pane column. | No empty bands or dead wrappers |
| AV1 | A theme may pad or surface the panes; it may not change which segment a pane takes. | Structure is the contract |
| PR1 | No state, handlers or per-frame work. | Pure layout |

| State | Carried by | Painted by |
|---|---|---|
| single pane | base `.ttwo` column | `.ttwo-pane` |
| book fold | `@media (horizontal-viewport-segments: 2)` row | segment widths |
| tabletop fold | `@media (vertical-viewport-segments: 2)` column | segment heights |

ORD1: the closure of a fold or rotation re-evaluates the media query and `env()` values in the
same cascade pass; a hinge whose angle or rectangle changes without changing the segment answers
does not re-resolve the sheet.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | TwoPane MUST NOT add a role, accessible name or tab stop; focus order follows source order (`first` then `second`). | 1.3.1, 2.4.3 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `TwoPane` / `.ttwo` | target | The flex container filling its parent |
| `ttwo-pane` | target | One pane, a flex column |
| `ttwo-pane-first`, `ttwo-pane-second` | target | Segment-specific sizes on a folded display |

- **Attributes:** none.
- **Variables:** reads `env(viewport-segment-width ...)`, `env(viewport-segment-height ...)`, and
  `@media (horizontal-viewport-segments)` / `(vertical-viewport-segments)` from the host.
- **Tokens read:** none; layout only.

## 7. Relationships

Composes `View`; named slots use ADR-131. Related: [Layout](Layout.md), [SafeArea](../safe-area-v1.md). The catalogue row is in [layout.md](../../design/component-catalogue/layout.md).

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR4, AR1 | `library_layout_utility` (lowers, validates, sheet rules exist) | static | Missing rule or lowering error |
| FR1, FR4 | `library_slots` (two conditional named slots, no children slot) | static | Slot missing or unconditional |
| FR1 to FR3 | `library_two_pane_runtime` (flat, book, tabletop bounds through AppHost) | folded and flat | Pane overlaps hinge or wrong segment |

## 9. Current state

Implemented in `packages/tessera-ui/TwoPane.tsx` and `two-pane.css`. The flat state is a single
column with both panes visible (the component does not hide `second`), which is the conservative
V1 reading of "one pane": content is never dropped by a fold change. Folded states use the
viewport-segment environment and media features the host and preview share, so the native app,
the preview and the test see the same segments. The gallery's `layout` page shows both states
(goldens `layout_light` and `layout_fold`). Not covered yet: a pane switcher (tabs) for a device that
shows one pane at a time.

## 10. Decisions and open questions

- **DEC1:** Two named `ReactNode` slots (`first`, `second`) rather than a `children` list: the two
  regions have fixed roles and a component cannot forward a caller's children into another slot.
- **DEC2:** The flat state keeps both panes stacked instead of hiding one; no content is lost
  when a device folds/unfolds.
- **Open:** whether a `pane="first|second"` controlled single-pane mode is needed for phones.

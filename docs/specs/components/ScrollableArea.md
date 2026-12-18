# ScrollableArea

The tier-1 scroll container of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3, written against the [template](_template.md). It is the library's named wrapper over the
engine's `Scroll` intrinsic: the box a caller scrolls, with stable part names for a theme. The
engine paints the overlay scrollbar (#1274, closed); this component adds the styling surface, not a
second scroll implementation.

```text
component: ScrollableArea
family: Layout
tier: 1
status: draft
implementation: complete (packages/tessera-ui/ScrollableArea.tsx, scrollable-area.css)
verified_by: [library_scrollable_area]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `className`, `children` | section 3 |
| Behavior | A vertical `Scroll` box whose inner `content` column holds the caller's children | FR1 to FR3 |
| Accessibility | The `Scroll` intrinsic is a focusable `scroll view`; the wrapper adds no role | AR1, AR2 |
| Theming | Two targets (`viewport`, `content`); the thumb colour is `scrollbar-color` from `--border-strong` | section 6 |
| Compatibility | A closed budget prop is never removed in a minor release | AV1 |

## 2. Intent and ownership

A ScrollableArea is a bounded box whose content can be longer than the box: a list pane, a settings
column, a log. It is the component a caller reaches for instead of a bare `<Scroll>` so the box has
a stable class and part names a theme can target.

- **Owns:** the box's class, the inner `content` column, and the part names a theme styles.
- **Does not own:** scrolling itself. The wheel, pointer drag, keyboard and the overlay scrollbar
  are the engine's (`src/ui/scene/scrollbar.hpp`, `src/ui/paint/paint_scrollbar.cpp`), and the
  scroll offset is the engine's API, not a prop here.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `className` | string | `""` | Extra classes on the scroll box, beside `tsca` | n/a |
| `children` | nodes | empty | The content the box scrolls | n/a |

`axis` is deliberately **not** a prop: `Scroll.axis` accepts a literal only (the JSX subset refuses
a dynamic `axis`, the same rule `role` follows), so a component cannot forward one. A caller that
needs a horizontal or two-axis box uses `<Scroll axis="x">` directly.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The component MUST render one `Scroll` box (axis `y`) containing one `content` column that holds the caller's children. | The engine scrolls; the component only names the parts. |
| FR2 | The box MUST take the caller's `className` beside its own `tsca`, so a caller's layout class wins without replacing the part names. | A caller styles placement; the component keeps its own identity. |
| FR3 | The component MUST add no scroll state of its own: the offset, the thumb and the reveal/hold/fade live in the engine's node. | A second source of truth would desynchronise the thumb from the content. |
| AV1 | A theme may restyle the box and the content column and may change the thumb through the engine's scrollbar token; it may not replace the engine's scrollbar with a component-drawn one. | The scroll feel is the engine's; the look is not. |
| PR1 | The component MUST allocate one box and one column, nothing per frame. | A scroll box is on the steady path. |

| State | Carried by | Painted by |
|---|---|---|
| idle | the engine's scrollbar hold elapsed | the engine (thumb fades) |
| hover/reveal | the engine's reveal state | the engine |
| focused | the intrinsic's `:focus-visible` | the engine's focus ring |
| overflow-x | not expressible (vertical only here) | n/a |

| Id | Rule |
|---|---|
| ORD1 | A `className` the caller passes never overrides `tsca`'s `flex`/`box-sizing`; both classes apply and the caller's rule wins only by specificity, as with any two classes. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The intrinsic is a focusable `scroll view`, so a keyboard user can reach the box and scroll it; the wrapper adds no tab stop. | 2.1.1 |
| AR2 | The wrapper adds no role or name of its own; a caller that needs a name sets `aria-label` on its own content or wraps the area. | 4.1.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `viewport` | target | The `Scroll` box itself (`tsca`); carries the caller's `className`. |
| `content` | target | The inner column (`tsca-content`) the children ride. |
| `thumb` | delegatesTo engine | The overlay scrollbar thumb is painted by `paint_scrollbar.cpp` from the node's scroll state, not a component child. |

- **Attributes:** none of its own; the intrinsic carries `scroll view` and its focus.
- **Variables:** none of its own (no `--scrollable-area-*` yet); the thumb colour comes from `--border-strong` through `scrollbar-color`.
- **Theme keys:** `base` for the box and the column; the thumb is themed by overriding `scrollbar-color` on the part (default: `--border-strong`, no track).
- **Tokens read:** `--border-strong` (3:1 against the surfaces in every shipped theme) and the theme's surface tokens.

## 7. Relationships

- **Composes:** the `Scroll` intrinsic, a `View` for the content column, the caller's children.
- **Hooks:** none; `useScrollableArea` (ADR-064 item 7) is not implemented — the engine owns the
  scroll state, so the hook has nothing to add until a caller needs to script the offset (section 9).
- **Families:** Layout. Used by a list pane, a settings column and a log; a `VirtualList` inside it
  reports its logical length to the engine's scrollbar, not its realized rows (#1280).

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 | `library_scrollable_area` (one box, one content child) | rest | Missing column or box |
| FR2 | Evidence gap: no runtime test for a caller class | rest | `tsca` replaced |
| FR3 | `library_scrollable_area` (no state declared) | all | Component owns a scroll offset |
| AV1 | Evidence gap: no golden per theme | all | Unreadable thumb in one theme |
| PR1 | Evidence gap: no allocation probe | rest | Per-frame allocation |
| ORD1 | Evidence gap: no class-merge test | rest | Caller class drops `tsca` |
| AR1, AR2 | Evidence gap: no accessibility snapshot test | focused | Lost focus, added role |

## 9. Current state

`packages/tessera-ui/ScrollableArea.tsx` and `scrollable-area.css` implement the wrapper: a vertical
`Scroll` box with a `content` part a theme reaches through `::part(content)`. This is the V1 widget
set's scroll container (the `ScrollView` slot of [v1-widget-set.md](../../design/v1-widget-set.md)
section 2). The engine's overlay scrollbar (#1274) is what draws and drives the thumb.
`library_scrollable_area` lowers the TSX, assigns identity, validates, generates C++, and checks the
`content` part and the sheet.

Gaps against sections 3 to 6:

- **Vertical only.** `Scroll.axis` accepts a literal only, so a component cannot forward it; a
  caller that needs a horizontal or two-axis box uses `<Scroll axis="x">` directly. This is the JSX
  subset's rule, not a ScrollableArea choice, and it is recorded here rather than worked around.
- **No `useScrollableArea` hook.** ADR-064 item 7 names it; the engine owns the scroll state, so a
  hook would need an engine API to script the offset, which does not exist yet.
- **No gallery page or golden.** The test proves lowering, identity, validation, the part and the
  sheet; there is no rendered page, theme golden or accessibility snapshot yet.
- **No `aria-label` passthrough.** A caller that needs the box named has to set the attribute on its
  own content; a `label` prop is an open question.

## 10. Decisions and open questions

- **DEC1:** ScrollableArea wraps the engine `Scroll`, not its own scroll implementation, so the
  scroll feel, the thumb and the accessibility stay in one place.
- **DEC2:** The content column is an explicit `View` so a theme has a stable element to style
  (padding, gap, background) that the scroll box itself does not.
- **DEC3:** No `axis` prop, because the intrinsic takes a literal; a horizontal box is a direct
  `<Scroll axis="x">` today.
- **Open:** whether to add `useScrollableArea` once the engine exposes an offset API, and what it
  would own that the engine does not.
- **Open:** whether the component should take a `label`/`aria-label` prop so a named region does not
  need a caller wrapper.

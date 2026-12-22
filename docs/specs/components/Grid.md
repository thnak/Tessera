# Grid

The tier-1 track container of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3, written against the [template](_template.md). It lays its children out on a CSS Grid track
list, so a settings pane or a tile wall is a two-dimensional layout rather than a row of flex items.

```text
component: Grid
family: Layout
tier: 1
status: draft
implementation: complete (packages/tessera-ui/Grid.tsx, grid.css)
verified_by: [library_number_grid]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `columns`, `gap`, `children` | section 3 |
| Behavior | The box is `display: grid` with `repeat(columns, 1fr)` tracks and a token gap | FR1 to FR3 |
| Accessibility | No role of its own; children keep semantics and reading order | AR1 |
| Theming | One target (`grid`); the gap class and colours are theme tokens | section 6 |
| Compatibility | `columns` is 1 to 12 equal tracks; mixed tracks are the caller's own declaration | AV1, AV2 |

## 2. Intent and ownership

A Grid is the two-dimensional sibling of `Stack`: a caller that wants a fixed number of equal
columns with a uniform gap reaches for it instead of writing a style object. The engine implements
the grid ([`grid-v1.md`](../grid-v1.md), `GridEngine`), so the component contributes the
declarations and the look, not a layout algorithm.

- **Owns:** the box's `display: grid`, the `grid-template-columns` it computes from `columns`, and
  the `gap` class.
- **Does not own:** the placement of any child (an item that spans columns sets `grid-column`
  itself), the track sizes beyond the equal-`fr` count, or any role.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `columns` | `int` | `2` | The number of equal-width tracks | Compile error outside `int` |
| `gap` | "none", "sm", "md", "lg" | "md" | The row and column gap, a space token | Unknown value draws no gap class |
| `children` | nodes | empty | The items placed on the tracks | n/a |

`columns` is an `int`, not a track list, because the JSX subset has no computed track list type:
a caller that needs `160px 1fr` or a `minmax()` track sets `grid-template-columns` in its own
style/class and uses the `tgrd` class for the look.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The box MUST be `display: grid` with `grid-template-columns: repeat(<columns>, 1fr)`, written inline because the count is computed. | One equal-track grid covers the common case without a style per count. |
| FR2 | The box MUST apply the `gap` class, one of four space tokens, to both axes. | A grid whose rows and columns gap differently is the caller's own declaration. |
| FR3 | The component MUST keep no state and MUST render exactly one box with the children spliced into it. | A grid is a layout container, not a widget. |
| AV1 | A theme may restyle the box and the gap token; it may not change the track count the prop states. | The count is the contract; the spacing is the look. |
| AV2 | A caller MAY set its own `grid-template-columns` on the `tgrd` box; the inline declaration from `columns` wins over a sheet rule, so such a caller passes `columns={1}` or writes its own box. | Inline declarations beat the cascade; the component must not silently override a class. |
| PR1 | The box MUST allocate one node and one inline declaration, nothing per frame. | A grid is a common steady-state container. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tgrd` | the engine's grid layout |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The box has no role and no tab stop; its children keep their own semantics. | 1.3.1 |
| AR2 | Reading order is document order: the component MUST NOT reorder children, so a screen reader follows the same order the tracks do not change. | 1.3.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `grid` | target | The box (`tgrd`); carries `display: grid` and the caller's children. |

- **Attributes:** none.
- **Variables:** none yet.
- **Theme keys:** `base` only.
- **Tokens read:** the four `--space-*` tokens behind the gap classes.

## 7. Relationships

- **Composes:** nothing; a single box with spliced children.
- **Hooks:** none.
- **Families:** Layout, beside `Stack` (one axis) and `AspectRatio` (a ratio box). A `Card` inside a
  Grid tile is the common composition.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 | `library_number_grid` (the root carries an inline `grid-template-columns` template) | rest | No track declaration |
| FR2 | `library_number_grid` (the sheet styles every gap class) | all gaps | Missing gap rule |
| FR3 | `library_number_grid` (no state declared) | rest | Component owns state |
| AV2 | Evidence gap: no cascade test for a caller's own track list | rest | Caller class silently ignored |
| PR1 | Evidence gap: no allocation probe | rest | Per-frame allocation |
| AR1, AR2 | Evidence gap: no accessibility snapshot test | all | Added role, reordered children |

## 9. Current state

`packages/tessera-ui/Grid.tsx` and `grid.css` implement the box. `library_number_grid` lowers both
this component and `NumberInput`, assigns identity, validates, generates C++, and checks the inline
track template and the gap rules.

Gaps against sections 3 to 6:

- **No track-list prop.** `columns` is a count of equal `fr` tracks; a mixed list (`160px 1fr`,
  `minmax()`) is written by the caller. The JSX subset does not compute a track list from props.
- **No responsive count.** `repeat(auto-fill, …)` is out of scope for V1 (grid-v1.md section 7),
  and a `@media`/`@container` rule cannot change an inline declaration.
- **No runtime check.** Shown on the gallery Layout page (goldens `layout_light` and `layout_dark`); the unit test
  proves lowering, identity, validation, the inline declaration and the sheet.

## 10. Decisions and open questions

- **DEC1:** The track list is inline, not a fixed sheet rule per count, because `columns` is a
  computed value and the engine reads the result as an ordinary declaration.
- **DEC2:** `columns` is an `int`, not a string, so the component cannot accept an arbitrary track
  list; a track list with mixed sizes is the caller's own declaration (AV2).
- **Open:** whether to add a `minColumnWidth` prop that lowers to
  `repeat(auto-fill, minmax(<width>, 1fr))` once `auto-fill` is in the grid subset.

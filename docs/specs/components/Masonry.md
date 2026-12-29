# Masonry

The uneven-height wall of the stage 4 catalogue
([component-library](../../design/component-library.md) section 3), written against the
[template](_template.md).

```text
component: Masonry
family: Layout
tier: 4
status: current
implementation: complete (packages/tessera-ui/Masonry.tsx, masonry.css)
verified_by: [gallery_data_views_runtime, gallery_golden_data_views_light]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `columns`, `minColumnWidth`, `gap`, `children` | section 3 |
| Behavior | `display: grid-lanes`: each child takes the shortest lane | FR1, FR2 |
| Accessibility | No role; reading and focus order are document order | AR1 |

## 2. Intent and ownership

A Masonry packs cards or pictures of different heights without ragged row gaps. The engine lays it
out ([grid-lanes-v1](../grid-lanes-v1.md)); the component writes the declarations.

- **Owns:** the lane template and the gap.
- **Does not own:** item sizes, any role, or virtualization.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `columns` | int, 1 to 12 | 3 | Number of equal lanes | Compile error outside `int` |
| `minColumnWidth` | px | 0 | Above 0: `repeat(auto-fill, minmax(<px>, 1fr))` instead of `columns` | n/a |
| `gap` | "none", "sm", "md", "lg" | "md" | Lane and item gap, space tokens 0, 1, 2, 4 | Unknown draws no gap class |
| `children` | nodes | required | The items | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The box MUST be `display: grid-lanes`; the lane template is inline because it is computed. | Engine layout, no script measuring. |
| FR2 | The component MUST NOT reorder or wrap children. | Order is the caller's. |

PR1: one node and one inline declaration.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | No role or Tab stop; placement does not change reading or focus order. | 1.3.2, 2.4.3 |

## 6. Anatomy, parts and theming

One part, `tmas` (with `tmas-gap-<size>`); tokens `--space-1`, `--space-2`, `--space-4`.

## 7. Relationships

Composes nothing; [`Grid`](Grid.md) is the row-aligned sibling.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2 | `gallery_data_views_runtime` (shortest-lane positions from the real layout) | three lanes | Wrong lane |
| Look | `gallery_golden_data_views_{light,dark,high_contrast}` | per theme | Pixel difference |

Evidence gap: no test lays out the `minColumnWidth` form.

## 9. Current state

Implemented. Not virtualized: [virtualization-v1](../virtualization-v1.md) excludes masonry, so
every item is realized. No item spans (grid-lanes places a span as one lane).

## 10. Decisions and open questions

- DEC1: the component is named `Masonry`, as the catalogue has it; the CSS value is `grid-lanes`.

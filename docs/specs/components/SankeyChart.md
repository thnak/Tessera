# SankeyChart

Flows between nodes: columns of nodes with ribbons whose width matches the flow value. **Blocked as a TSX component** (section 9); the layout, drawing, hover, tween and text exist in C++ (`chart_sankey*.hpp`).

```text
component: SankeyChart
family: Data Visualization
tier: 4
status: draft
implementation: none (blocked; C++ SankeyRaster exists in include/tessera/ui/chart/chart_sankey*.hpp)
verified_by: []
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `id` (surface), node and link data held by the host surface | section 3 |
| Behavior | A surface box that a Sankey ChartSurface paints into | FR1 to FR2 |
| Accessibility | `group` named by label; the surface sets the `img` text | AR1 to AR2 |
| Theming | Theme tokens only, no colour literals; parts in section 6 | section 6 |
| Compatibility | Closed prop values are never removed in a minor release | AV1 |

## 2. Intent and ownership

- **Owns (planned):** the labeled group and the surface box, like `LineChart`.
- **Does not own:** layout and drawing (`SankeyRaster`), data.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Chart name | n/a |
| `id` | string | required | Surface attach id | empty is not attachable |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The component MUST be a `group` named by `label` holding one surface box with `id`. | Same pattern as `LineChart`: the subset has no dynamic path. |
| FR2 | Ribbons, node rects and labels MUST be painted by the attached surface, not by TSX. | Ribbons are cubic bands the box path cannot draw. |
| AV1 | A theme may change colours, spacing and sizes; it may not remove the non-colour signal of a state. | Meaning must survive a monochrome theme. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | Role `group` named by `label`; the surface sets name and value text from nodes and links. | 1.1.1 |
| AR2 | Node and link keyboard focus is not built. | 2.1.1 |

## 6. Anatomy, parts and theming

Starting anatomy from the [catalogue](../../design/component-catalogue/data-visualization.md).

| Part | Mapping | Notes |
|---|---|---|
| `tsankey` | target | Root (planned) |
| `tchart-surface` | target | Surface box, shared with the line chart |

- **Attributes:** `role="group"`, `aria-label`, surface `id`.
- **Variables:** none.
- **Tokens read:** Chart tokens as `LineChart`.

## 7. Relationships

Companion of `LineChart` and the options `Chart`; design in [chart-companion-types.md](../../design/chart-companion-types.md) section 5.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2 | None yet (blocked). The C++ raster is verified by `chart_sankey`, `chart_sankey_draw`, `chart_sankey_tween`, `chart_sankey_text`. | n/a | n/a |

## 9. Current state

**Blocked.** No TSX file is added. Missing capability: `ChartSurface` has no Sankey factory (`ChartSurface::make_sankey` over `SankeyRaster`; `chart_surface.hpp` lists sparkline, line, area, pie, options, polar and map only), so nothing can attach to a TSX surface box. A faithful pure-TSX Sankey is impossible in the subset (no path or curved ribbon node). No issue or ADR number was found for it; the design row is [chart-companion-types.md](../../design/chart-companion-types.md) section 5.1.

To unblock: add `ChartSurface::make_sankey`, then a `SankeyChart.tsx` identical in shape to `LineChart.tsx` without the axis.

## 10. Decisions and open questions

- **DEC1:** Specified now so the wrapper lands in one step when the surface factory exists.
- **Open:** node drag and keyboard focus (C++ side, not built).

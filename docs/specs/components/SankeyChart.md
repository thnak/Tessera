# SankeyChart

Flows between nodes: columns of nodes with ribbons whose width matches the flow value. The TSX component is the labeled frame and one surface box; a Sankey `ChartSurface` (`ChartSurface::make_sankey` over `SankeyChartRaster`, `sankey_chart.hpp`) paints the layout, ribbons, labels, hover and tween into it.

```text
component: SankeyChart
family: Data Visualization
tier: 4
status: draft
implementation: packages/tessera-ui/SankeyChart.tsx (frame); include/tessera/ui/chart/sankey_chart.hpp (surface raster)
verified_by: [codegen_chart_sankey_runtime, sankey_chart, chart_sankey_golden]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `id` (surface); node and link data held by the host surface | section 3 |
| Behavior | A surface box that a Sankey ChartSurface paints into | FR1 to FR4 |
| Accessibility | `group` named by label; the surface sets the `img` value text and data table | AR1 to AR3 |
| Theming | Theme tokens only, no colour literals; parts in section 6 | section 6 |
| Compatibility | Closed prop values are never removed in a minor release | AV1 |

## 2. Intent and ownership

- **Owns:** the labeled group and the surface box, like `LineChart` without the axis.
- **Does not own:** layout and drawing (`SankeyChartRaster` over `SankeyRaster`), data (a `SankeySpec` in the developer-owned class, built in C++ or mapped from the typed `<Chart type="sankey">` records with `sankey_spec_from_records`, [chart-options-typed.md](../../reference/chart-options-typed.md) section 5.6).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Chart name | n/a |
| `id` | string | required | Surface attach id | empty is not attachable |

The surface is configured in C++: `SankeyChartConfig { width, height, spec, background, text }` with `SankeySpec { data, options }`. `SankeyChartOptions`: `align` (left, right, center, justify; default justify), `node_width` (16), `node_padding` (8), `loop_back_edges`, `gradient` (true), `link_opacity` (0.5), `hover_dim` (0.25), `labels` (true), `show_values`, `tooltip` (true), `dark`, `value_format`, `animations` (off by default).

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The component MUST be a `group` named by `label` holding one surface box with `id`. | Same pattern as `LineChart`: the subset has no dynamic path. |
| FR2 | Ribbons, node rects and labels MUST be painted by the attached surface, not by TSX. | Ribbons are cubic bands the box path cannot draw. |
| FR3 | The surface MUST redraw only when the spec, the hover or the tween changed; a static diagram schedules no wake. | Static UI idles with zero presents. |
| FR4 | Hover over a node or link MUST keep it, its links and their end nodes and dim the rest; with a text backend a readout box (node in and out, link value and share) follows the pointer. A spec change tweens by node id when animations are on; reduced motion shows the end state at once. | Design section 5 of chart-companion-types.md. |
| FR5 | Bad data MUST NOT throw: dropped nodes and links and out-of-range options are Warning diagnostics (`validate_sankey_spec`). | A diagram always shows what is valid. |
| AV1 | A theme may change colours, spacing and sizes; it may not remove the non-colour signal of a state. | Meaning must survive a monochrome theme. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | Role `group` named by `label`; the surface box is an `img` named by `label`. | 1.1.1 |
| AR2 | The host sets the box value text from the surface: node and link counts, then every link as "source to target value" (at most 64, then "and N more"); the data table fallback lists source, target and value per link. | 1.1.1, 1.3.1 |
| AR3 | Node and link keyboard focus is not built; nothing in the frame is focusable. | 2.1.1 |

## 6. Anatomy, parts and theming

Starting anatomy from the [catalogue](../../design/component-catalogue/data-visualization.md).

| Part | Mapping | Notes |
|---|---|---|
| `tsankey` | target | Root, 360 by 240 px |
| `tsankey-surface` | target | Surface box, fills the root |

- **Attributes:** `role="group"`, `aria-label`, surface `id` with `role="img"`.
- **Variables:** none.
- **Tokens read:** none in the frame; the surface draws node colours from the spec (records fall back to `options.colors`, then the chart palette of the theme mode).

## 7. Relationships

Companion of `LineChart` and the options `Chart`; design in [chart-companion-types.md](../../design/chart-companion-types.md) section 5.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, AR1, AR3 | `codegen_chart_sankey_runtime` (real `SankeyChart.tsx` under `TestApp`) | mounted | role, name or focusability wrong |
| AR2 | `codegen_chart_sankey_runtime` (value text on the box after attach and after `set_spec`), `sankey_chart` (`text_alternative`, `surface`) | static, updated | text missing or stale |
| FR2, FR3 | `sankey_chart` (`retained`, `surface`), golden `sankey_surface` in `chart_sankey_golden` | static, hovered | extra redraws, pixels differ |
| FR4 | `sankey_chart` (`hover`, `labels`, `animation`), `codegen_chart_sankey_runtime` (tween settles, reduced motion) | hover, update | opacities, readout or tween wrong |
| FR5 | `sankey_chart` (`validation`), `codegen_chart_sankey_runtime` (record diagnostics) | bad data | throw or missing diagnostic |

## 9. Current state

**Built** (#1614). `SankeyChart.tsx` is the frame; `ChartSurface::make_sankey` and `sankey()` host `SankeyChartRaster`; the typed records (`ChartSankeyNodeRec`, `ChartSankeyLinkRec`, `ChartSankeyRec` in `Chart.tsx`) map with `sankey_spec_from_records`. Not built: node and link keyboard focus, node dragging, the ribbon grow-in from the source, and a gallery page (the gallery driver runs no `ChartSurfaceHost`).

## 10. Decisions and open questions

- **DEC1:** Specified first so the wrapper landed in one step when the surface factory existed.
- **DEC2:** The frame takes no data props; the data is a `SankeySpec` in C++ (or the `<Chart type="sankey">` records), like every other surface chart.
- **Open:** node drag and keyboard focus (C++ side, not built).

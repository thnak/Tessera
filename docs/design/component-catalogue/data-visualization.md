# Data Visualization

The chart family. Astryx splits one `Chart` shell from composable marks (axis, grid, legend,
swatch, tooltip) and ships experimental mark packages beside it; Tessera draws the same kinds
through the options record and its own rasters.

Part of the [component catalogue](README.md). Columns: the Astryx public name, the
package it ships in (`core`, `charts`, `richtext`, `vega`, or the experimental `lab`),
its named anatomy parts, and the Tessera component that fills the role today.

| Component | Package | Anatomy (named parts) | Tessera |
|---|---|---|---|
| `Chart` | charts | Header; Plot; Grid and axes; Legend; Tooltip and interactions; Data table | Built — Chart |
| `ChartArea` | lab | — | Built — AreaChart |
| `ChartAxis` | charts | Axis edge line; Tick marks; Tick labels | Built — ChartAxisX/Y |
| `ChartBar` | lab | — | Built — BarChart |
| `ChartCandlestick` | lab | — | Built — ChartCandlestick (box mark; Spec — Stock chart for the raster) |
| `ChartDot` | lab | — | Built — Sparkline / scatter |
| `ChartDotGL` | lab | — | Planned |
| `ChartDotGLInteractive` | lab | — | Planned |
| `ChartErrorBar` | lab | — | Built — ChartErrorBar |
| `ChartGrid` | charts | Grid lines | Built — ChartGrid |
| `ChartHeatmapGL` | lab | — | Spec — Heatmap |
| `ChartLegend` | charts | Legend list; Legend entry; Series swatch; Series label | Built — ChartLegend |
| `ChartLine` | lab | — | Built — LineChart |
| `ChartStreamGL` | lab | — | Planned |
| `ChartSwatch` | charts | Series swatch | Built — ChartSwatch |
| `ChartTooltip` | charts | Layer host; Tooltip card; Series row; Hover indicator; Hover dot | Partial — C++ chart tooltip |
| `RadialChart` | lab | — | Built — Gauge / polar |
| `SankeyChart` | lab | — | Spec — SankeyChart (built: frame over `ChartSurface::make_sankey`, #1614) |
| `ThreeDBar` | lab | — | Planned (post-V1) |
| `ThreeDChart` | lab | — | Planned (post-V1) |
| `ThreeDScatter` | lab | — | Planned (post-V1) |
| `ThreeDScatterGL` | lab | — | Planned (post-V1) |
| `ThreeDSurface` | lab | — | Planned (post-V1) |
| `VegaChart` | vega | — | Planned (post-V1) |

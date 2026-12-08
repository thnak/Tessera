# Chart companion types: Sankey, Gantt, Tree, Stock

Status: plan (2026-12-08). Owner request: besides the core chart set of
[`chart-apexcharts-parity.md`](chart-apexcharts-parity.md), the library needs the four companion
visualizations that the ApexCharts family offers as separate products: sankey, gantt, tree and stock. As in
the parity note, those products are **design references only**: no code, text, examples, palettes or assets
are copied, no package is linked, and their names are not used in Tessera identifiers. Tessera names are
`SankeyChart`, `GanttChart`, `TreeChart` and `StockChart`. Each product has its own licence terms; the
analysis of the parity note (section 8) applies to all four, and the algorithms below (layered flow
layout, tidy tree layout, critical path, technical indicators) are textbook methods implemented from
their published descriptions.

Status words are the same as in the parity note (**done**, **unit**, **engine**, **planned**,
**blocked**). Nothing here is built yet.

## 1. Shared prerequisites

| Need | Status | Notes |
| --- | --- | --- |
| Text inside charts (labels, axis text, node text) | blocked | the path seam has no text; options charts draw no labels today. Use the text engine (`src/ui/text`) for retained text boxes laid over the raster, or scene nodes for node content (Tree, Gantt rows) |
| Datetime scale and ticks | unit | `chart_time_ticks` (UTC); the time types, zones and precision rules are in [`chart-time-model.md`](chart-time-model.md); locale formats wait for #1084 |
| Zoom, pan, brush, synced charts | planned | parity note section 5; Stock and Gantt both need them |
| Tooltip surface, legend toggles, annotations | planned | parity note sections 5 and 6 |
| Animation | unit | `ChartTween`; flows, bars and nodes reuse it |
| Large data windowing | engine | `VirtualList`/`VirtualGrid` for Gantt rows and big trees |

## 2. StockChart

Candlestick and OHLC with a volume pane, line/area overlays, technical indicators, a navigator (brush) and
a crosshair. It is the smallest step from the core set, so it ships first.

- **Types:** candlestick, OHLC, line, area, volume histogram; up/down colors with a non-color cue (hollow
  versus filled body) for accessibility.
- **Layout units (pure C++):** `layout_candles` (body, wicks, width from the datetime band), `layout_volume`.
- **Indicators (pure C++, deterministic, tested against hand-computed series):** SMA, EMA, Bollinger bands,
  RSI, MACD, VWAP; an indicator is a derived series, not a new chart type.
- **Axes:** datetime axis with market gaps (skip non-trading intervals), log scale, right-hand price axis,
  last-price marker line.
- **Interaction:** crosshair with OHLC readout, wheel zoom, drag pan, brush navigator, synced panes.
- **Streaming:** append ticks through `ChartSeriesRing`; the last candle updates in place, no per-tick animation.
- **Animation:** initial candle grow from the open, update tween for the live candle only.
- **Prerequisite rows in the parity note:** candlestick, boxPlot, datetime axis, brush, zoom.

## 3. TreeChart

Hierarchy and org charts. Nodes are real Tessera subtrees, which is a Tessera advantage: a node is any
component (avatar, text, badge, button) with normal layout, input and accessibility, not a drawn box.

- **Layout unit (pure C++):** tidy tree layout (Reingold-Tilford style with subtree contours) for the four
  directions top-to-bottom, bottom-to-top, left-to-right and right-to-left; node sizes come from the layout
  engine measurement of each node's content; sibling and level gaps are options.
- **Edges:** straight, curved (cubic) and orthogonal routing as path shapes; edge styles reuse the stroke
  and dash features of the parity note.
- **Interaction:** expand and collapse with a tween, pan and zoom, fit to view, keyboard navigation with
  `aria-expanded`, selection and a callback per node.
- **Scale:** windowing of off-screen nodes for trees with thousands of nodes.
- **TSX shape:** `<TreeChart data={...}>{(node) => <NodeCard .../>}</TreeChart>`; a node template is a slot
  of the library component, subject to the slot and list-record rules of the subset (record-typed props
  are the same gap as the options record).

## 4. GanttChart

Project schedules: tasks, groups, milestones, dependencies, progress, a timeline header.

- **Model:** task `{id, label, start, end, progress, group, dependsOn[], milestone}` (integer epoch seconds
  or day numbers; no wall clock).
- **Units (pure C++):** timeline scale (day, week, month, quarter, year from `chart_time_ticks`),
  row and bar layout, dependency arrow routing (finish-to-start, start-to-start, finish-to-finish,
  start-to-finish; orthogonal paths avoiding bars), **critical path** (longest path over the dependency
  graph with cycle detection and a diagnostic), working-day calendars, today marker, weekend shading.
- **Rendering:** the left task table is ordinary Tessera rows (`Table`/`Tree` families), the bar area is a
  chart surface; rows are virtualized.
- **Interaction:** zoom levels, scroll sync between table and bars, drag to move, drag edges to resize,
  link drawing, with `onTaskChange` callbacks and a keyboard alternative (arrow keys move by one day);
  editing is optional and off by default.
- **Accessibility:** a data table fallback (tasks as rows) and per-task names with dates and progress.

## 5. SankeyChart

Flows between nodes.

- **Model:** nodes `{id, label, color}` and links `{source, target, value}`.
- **Layout unit (pure C++):** layer assignment by longest path, node height proportional to the larger of
  in and out value, vertical placement with iterative relaxation and barycentric crossing reduction,
  alignment options (left, right, center, justify), node padding, link ribbons as cubic curves with a width
  that matches the value; cycles are detected and reported as a diagnostic (and optionally the back
  edges are drawn as loops).
- **Interaction:** hover highlights a node and its links (dim the rest by opacity tween), tooltip with the
  value and share, optional node dragging that re-routes links, keyboard focus per node and link.
- **Rendering:** ribbons are filled paths with gradient from source to target color (gradient fill is the
  parity note's section 2 item); labels need text (section 1).
- **Animation:** ribbons grow from the source side; update tween by node id.

## 6. Order of work and evidence

1. Text-in-chart (section 1) and zoom/pan/brush from the parity note: both unblock three of the four.
2. StockChart: candles, volume, indicators, crosshair, brush, streaming.
3. TreeChart: layout unit, node templates, expand and collapse, pan and zoom.
4. GanttChart: timeline scale, bars, dependencies, critical path, then editing.
5. SankeyChart: layout unit, ribbons with gradient, hover highlight.

Each type lands as a pure layout unit with unit tests first, then drawing and a golden page, then
interaction and accessibility. A row moves to **done** only with a named test, here or in the parity note.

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
**blocked**). Sections 2 (Stock) and 3 (Tree) have their foundations built; the rest is not.

## 1. Shared prerequisites

| Need | Status | Notes |
| --- | --- | --- |
| Text inside charts (labels, axis text, node text) | blocked | the path seam has no text; options charts draw no labels today. Use the text engine (`src/ui/text`) for retained text boxes laid over the raster, or scene nodes for node content (Tree, Gantt rows) |
| Datetime scale and ticks | unit | `chart_time_ticks` (UTC) and `chart_zoned_time_ticks`; the time types, zones and precision rules are in [`chart-time-model.md`](chart-time-model.md); locale formats wait for #1084 |
| Zoom, pan, brush, synced charts | planned | parity note section 5; Stock and Gantt both need them |
| Tooltip surface, legend toggles, annotations | planned | parity note sections 5 and 6 |
| Animation | unit | `ChartTween`; flows, bars and nodes reuse it |
| Large data windowing | engine | `VirtualList`/`VirtualGrid` for Gantt rows and big trees |

## 2. StockChart

Candlestick and OHLC with a volume pane, indicators and a business-time axis. It is the smallest step from
the core set, so it ships first. It is its own raster, `StockChartRaster` (`stock_chart.hpp`), not a
`ChartType` of the options chart, because its data (OHLCV bars on a time axis) and its panes differ; the
record follows the options conventions (plain data, `validate_stock_chart` with `TESSERA_CHART_STOCK_*`
codes, a pure `build_stock_chart_scene`, a retained RGBA8 image from the path seam). No text is drawn.

| Piece | Status | Where, and the test beside it |
| --- | --- | --- |
| Glyph layout: candlestick body and wicks, OHLC stem and ticks, width from the time band, hollow-up cue, min body for a doji | done | `layout_candles`, `stock_band_width` (`stock_candles.hpp`); `stock_candles` (`test_candlestick_layout`, `test_hollow_cue_and_ohlc`, `test_invalid_and_clamp`) |
| Volume histogram | done | `layout_volume`; `stock_candles` (`test_volume_layout`) |
| Indicators: SMA, EMA, Bollinger, RSI (Wilder), MACD, VWAP; formulas in the header, hand-computed series | done | `stock_indicators.hpp`; `stock_indicators` (`test_sma` .. `test_vwap`) |
| Business-time axis: sessions per weekday, holiday list, calendar zone, offset and inverse, ticks | done | `StockBusinessScale` (`stock_calendar.hpp`); `stock_calendar` (`test_compressed_axis`, `test_inverse`, `test_holidays_and_errors`, `test_zone`, `test_ticks`) |
| Log price axis, right-hand price pane, last-price marker line | done (log, last price); axis on the right is planned | `StockPriceMap`, `stock_last_price`; `stock_candles` (`test_log_map_and_band`, `test_last_price`), `stock_chart` (`test_log_axis`, `test_cues_and_marker`) |
| Crosshair OHLC readout record (data only) | done | `stock_readout_at`, `StockChartRaster::readout_at`; `stock_candles` (`test_readout`), `stock_chart` (`test_raster_and_streaming`) |
| Drawing: candles or OHLC, volume pane, overlay lines and Bollinger band, RSI and MACD panes, grid, light and dark | done | `build_stock_chart_scene`, `StockChartRaster`; `stock_chart` (`test_panes_and_scene`, `test_business_axis`), `stock_chart_golden` (`stock_candles_light`, `stock_panes_light`, `stock_log_dark`) |
| Validation diagnostics `TESSERA_CHART_STOCK_*` | done | `validate_stock_chart`; `stock_chart` (`test_validation`) |
| Streaming: the last candle updates in place, new bars append, `max_bars` bounds memory, no per-tick animation | done | `stock_append`, `StockChartRaster::append`; `stock_candles` (`test_append`), `stock_chart` (`test_raster_and_streaming`, `test_max_bars_and_set_spec`), `stock_chart_golden` (streamed equals final) |
| Line and area close-price types, volume colours by theme options | planned | |
| Axis labels, price and time text, OHLC text readout | blocked | text in charts (section 1) |
| Wheel zoom, drag pan, brush navigator, synced panes | planned | parity note section 5 |
| Initial candle grow, tween of the live candle, incremental indicator update | planned | the live candle is drawn in its new state; every tick recomputes indicators in O(n times period) |
| `ChartSurface` factory, TSX element, accessibility text | planned | `describe_stock_chart` does not exist yet |

How the pieces fit. The caller's bars are strictly increasing in time and valid (finite, low at or below
open and close, high at or above them). The x axis is either **Time** (a linear `ChartTimeView` with
zone-aware ticks from `chart_zoned_time_ticks`, so a weekend is a wide gap) or **Business** (offsets from
`StockBusinessScale`, so a weekend takes no width). Either way the glyph width is the median gap between
neighbouring centres in pixels, so a gap never widens a candle. Panes stack price, volume, RSI, MACD
(RSI and MACD only when such an indicator is present); overlays (SMA, EMA, Bollinger, VWAP) extend the price
domain. Up candles are outlines and down candles filled (`hollow_up`, default on) so direction does not rely on
colour; OHLC glyphs use the open tick on the left and the close tick on the right.

Limits: a business range of more than 20,000 local days is refused (`TESSERA_CHART_STOCK_CALENDAR`);
sessions may not cross midnight (split a night session at 24:00); log ticks are evenly spaced in log space
(at powers of the nice step, not at 1, 2, 5 prices); named zones need a zone provider (time model, section 2).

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
- **TSX shape (planned, out of scope of the foundation):** `<TreeChart data={...}>{(node) => <NodeCard .../>}</TreeChart>`;
  a node template is a slot of the library component, subject to the slot and list-record rules of the
  subset (record-typed props are the same gap as the options record). Until that gap closes the
  component is used from C++ (below).

### 3.1 Status and evidence

The C++ component is `TreeChart` (`include/tessera/ui/chart/tree_chart.hpp`, target
`tessera_chart_tree`): a viewport node, a content node with one transform, and one absolutely
positioned wrapper per realized item that carries the user's subtree from a `NodeBuilder`. Placement is
style driven (the ordinary style and layout passes place the wrappers); node sizes come from the items
(an app that wants measured sizes measures the content with the layout engine and passes them in).

| Feature | Status | Evidence |
| --- | --- | --- |
| Tidy layout, four directions, gaps, variable sizes, collapsed subtrees | done | `chart_tree_layout_tests` (exact_small, drawing_rules, directions, collapsed_subtrees, identical_subtrees) |
| Linear time, no recursion: 100,000 deep, wide, binary and random trees | done | `chart_tree_layout_tests` (large_trees) |
| Error statuses (empty, forest, cycle, bad parent, size mismatch) | done | `chart_tree_layout_tests` (statuses) |
| Edge routing: straight, cubic, orthogonal, per direction | done | `chart_tree_edge_tests` |
| Scene component: real subtrees, roles, aria-level/posinset/setsize/expanded | done | `tree_chart_tests` (structure) |
| Expand and collapse, tween under `ChartTween`, reduced motion, idle | done | `tree_chart_tests` (collapse_snap, tweened) |
| Pan, zoom about a point, clamp, fit to view | done | `tree_chart_tests` (view) |
| Windowing of off-screen nodes (builder runs on entry, subtree dropped on exit), 10,000 nodes | done | `tree_chart_tests` (windowing, big_shapes) |
| Keyboard navigation, roving tab stop, focus, reveal; direction aware | done | `tree_chart_tests` (keyboard, keyboard_reveal_and_hit) |
| Placed-node pixels (transform, windowing, collapse) | done | `tree_chart_golden` (lavapipe, `tests/golden/gpu/tree_chart`) |
| Edge drawing in the scene (a path layer under the nodes) | planned | the routes exist (`TreeChart::edge_path`); a scene path paint layer is the open step |
| Pointer wiring (click selects/toggles, drag pans, wheel zooms) | planned | `hit_item`, `toggle`, `pan_by`, `zoom_at` exist; the router glue is open |
| Selection state and per-node callback beyond expand/active | planned | `on_expanded_changed`, `on_active_changed` exist |
| TSX `<TreeChart>` surface | blocked | record-typed props and slot templates, same gap as the options record |

Keyboard map (top-to-bottom; the arrows follow the layout axes in the other directions): the key towards
the children expands a collapsed node and otherwise moves to the first child, the key towards the root
moves to the parent, the cross keys move between siblings without wrapping, Home goes to the root, End
to the last shown node, Enter and Space toggle. Collapsing an ancestor of the active node moves the
active node and focus to that ancestor.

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

### 5.1 Status

The foundation is a pure layout unit plus drawing, probe, hover data and an update tween. Text labels,
node dragging, keyboard focus, tooltips and the ribbon grow-in are not built. Evidence per row (ctest names
`chart_sankey`, `chart_sankey_draw`, `chart_sankey_tween`, `chart_sankey_golden`):

| Feature | Status | Test (function) |
| --- | --- | --- |
| Model: nodes `{id, label, color}`, links `{source, target, value}` (`chart_sankey.hpp`) | done | `chart_sankey` (`layers_and_heights`) |
| Layers by longest path; node height proportional to `max(in, out)`; one shared scale for nodes and ribbons | done | `chart_sankey` (`layers_and_heights`) |
| Alignment left, right, center, justify | done | `chart_sankey` (`alignment`) |
| Barycentric ordering sweeps (bounded, 0 to 32) and relaxation rounds (bounded, 0 to 64) with collision resolution; node padding and width | done | `chart_sankey` (`crossings_are_reduced`, `large_and_deterministic`) |
| Link stacking at nodes ordered by the other end's position | done | `chart_sankey` (`stacking`) |
| Validation: duplicate ids, unknown ids, self links, negative or non-finite values; each drop is a diagnostic (`TESSERA_CHART_SANKEY_DUPLICATE_ID`, `_UNKNOWN_NODE`, `_SELF_LINK`, `_VALUE`) | done | `chart_sankey` (`validation`) |
| Cycle detection with `TESSERA_CHART_SANKEY_CYCLE`; back edges dropped, or kept as loop ribbons (`loop_back_edges`) | done | `chart_sankey` (`cycles`); loop drawn in `chart_sankey_golden` |
| 1,000 nodes and 10,000 links: bounded time, no overlaps, deterministic | done | `chart_sankey` (`large_and_deterministic`) |
| Ribbons as cubic bezier bands, width equals value times scale | done | `chart_sankey_draw` (`ribbon_geometry`) |
| Probe: node or link under a point | done | `chart_sankey_draw` (`probe`) |
| Hover highlight as data (dim the others) | done | `chart_sankey_draw` (`highlight`, `scene`) |
| Retained raster through the path seam: source-to-target stepped gradient (`chart_gradient`) or solid fallback, nodes as rects | done | `chart_sankey_draw` (`raster`), `chart_sankey_golden` (`analytic`, golden `sankey_panel`) |
| Update tween by node id (move, grow in, shrink out), hover dimming tween, reduced motion, idle zero-wake | done | `chart_sankey_tween` (all functions) |
| Labels, tooltip, node dragging, keyboard focus, ribbon grow-in from the source | planned | needs the chart text unit and the interaction layer |

## 6. Order of work and evidence

1. Text-in-chart (section 1) and zoom/pan/brush from the parity note: both unblock three of the four.
2. StockChart: candles, volume, indicators, crosshair, brush, streaming.
3. TreeChart: layout unit, node templates, expand and collapse, pan and zoom.
4. GanttChart: timeline scale, bars, dependencies, critical path, then editing.
5. SankeyChart: layout unit, ribbons with gradient, hover highlight.

Each type lands as a pure layout unit with unit tests first, then drawing and a golden page, then
interaction and accessibility. A row moves to **done** only with a named test, here or in the parity note.

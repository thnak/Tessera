# Chart interaction foundation

Status: implemented as pure units plus wiring, with the overlay drawing (section 8) (2026-12-08). Companion of
[`chart-apexcharts-parity.md`](chart-apexcharts-parity.md) section 5 and
[`chart-options-api.md`](chart-options-api.md). ApexCharts is a design reference only (parity doc
section 8); nothing here reuses its code, text or assets.

The interaction state of an options chart lives in `ChartInteraction`
(`include/tessera/ui/chart/chart_interaction.hpp`), one per options `ChartSurface` (`surface.interaction()`).
It owns the developer's full `ChartSpec` and derives the spec to draw (`effective_spec()`): the full spec
filtered by the legend, then windowed by the viewport. `ChartSurface::update()` pushes the effective spec
to the raster and feeds the drawn scene back, so tooltips and keyboard bounds describe what is on screen.
The options record stays plain data; handlers live on the controller. Every unit is deterministic: time is
`advance(dt_ms)`, input is raster pixels or plain values, no clock, no allocation while idle.

## 1. Zoom and pan: `ChartViewport`, `chart_window.hpp`

- A window on the x domain and one on the y domain inside the full data domain (`chart_domain`: category
  index range for bar, line, area; point extents for scatter and bubble; stack-aware; forced axis bounds win).
- `zoom_at(factor, fx, fy)` keeps the data under the pointer fixed; the wheel is a factor per notch.
  `pan` follows the drag, `begin_pinch` + `pinch(scale, fx, fy)` set the window from the window recorded at
  the pinch start (so the scale is relative, not cumulative). `zoom.type` (x, y, xy) limits the axes;
  `zoom.min_span` (fraction of the domain) and the full domain clamp every window; `reset` returns to full.
- A wheel step, `zoom_to_selection` and `reset` animate over `animations.dynamic_speed_ms` with the
  `animations.easing` curve (ChartTween conventions). A drag pan and a pinch snap (the content follows the
  fingers). Reduced motion or animations off snap everything; an idle viewport does nothing in `advance`.
- `apply_chart_window` turns a window into a spec: a category chart keeps categories floor(lo)..ceil(hi) (the
  window quantizes to whole categories) and a y window becomes `yaxis.min/max`; a scatter window becomes the
  axis bounds. `zoom.auto_scale` fits the y axis to the data inside the x window (5 percent padding).
- Gestures: `ChartInteraction::gesture(GestureEvent)` takes the Drag and Pinch events of
  `include/tessera/ui/gesture.hpp` (positions in raster pixels; the host converts).

## 2. Brush: `ChartBrush`

A selection window over the full domain with two handles, a draggable body and a new-selection drag in the
empty track (`hit`, `begin_drag`, `drag_to`, `end_drag`), clamped by the min span. Keyboard (with Control
held when `selection.enabled`): Left/Right move, Shift+Left/Right resize the upper edge, Alt+Left/Right the
lower edge, Home selects all. `ChartDragMode::Select` makes a plain drag sweep the brush; `selection_pixels`
maps the window to the plot for the host to draw; `zoom_to_selection` zooms to it.

## 3. Crosshair and tooltip: `chart_tooltip.hpp`

`build_chart_tooltip(spec, scene, pointer)` is a pure function over the layout probes
(`probe_bar`, `probe_scatter`, the nearest line point). It returns data, not glyphs: a title, one record per
series (name, formatted value, colour, value, index) and the crosshair lines. Shared lists every series at
the pointed category (bar, line, area); non-shared the one datum nearest the pointer; scatter and bubble are
always non-shared. `follow_cursor` and `fixed` choose the position. The tooltip surface is drawn on the
Tooltip layer of [`overlays-and-layers-v1.md`](../specs/overlays-and-layers-v1.md) (#1128):
`ChartSurfaceHost::tooltip_overlay(node)` returns the anchor in world pixels and the content record; opening
the overlay and mounting text is the owner's job (text drawing belongs to the text unit).

## 4. Legend: `ChartLegendState`

Hidden series and a highlight. `apply_legend` filters the series list before layout, pins every remaining
series to its palette colour (hiding series 0 does not recolour series 1) and dims the others' alpha while
one is highlighted. The last visible series cannot be hidden. `legend.on_item_click` is `Toggle` or `None`;
`legend.highlight_on_hover` switches the dim. `legend_items` is the data the host draws the legend from.

## 5. Events: `chart_events.hpp`

`click`, `mouseMove`, `legendClick`, `dataPointSelection`, `zoomed`, `selection`. Payloads are records of
integers, doubles and bools only, the callback payload shape of
[`jsx-subset-v1.md`](../specs/jsx-subset-v1.md) section 9.4; a missing series or point is -1. Indices refer to
the developer's spec (a hidden series or a zoomed-out category keeps its index).

## 6. Options record

`options.zoom {enabled, type, auto_scale, min_span}`, `options.selection {enabled, x_min, x_max}`,
`options.tooltip {enabled, shared, follow_cursor, fixed, fixed_x, fixed_y}`,
`options.legend {show, on_item_click, highlight_on_hover}`. Validation codes: `TESSERA_CHART_ZOOM`,
`TESSERA_CHART_ZOOM_IGNORED` (pie, donut), `TESSERA_CHART_SELECTION`, `TESSERA_CHART_TOOLTIP`.

## 7. Keyboard navigation and accessibility

`ChartKeyNav`: arrows move over points (Left/Right in a series, Up/Down across series, gaps skipped), Home/End,
Enter/Space toggle the data point selection, Escape clears. The focused point's label is the live text
(`ChartSurfaceAccessibility::live`, mapped by `ChartAccessibilityBinding` to `aria-live` and
`aria-valuetext`); `keynav_children` lists up to 24 points around the focus with label and bounds for
per-point accessibility children.

## 8. Drawing: the overlay

`chart_overlay.hpp` turns the controller's state into pixels. `ChartInteraction::overlay_model()` is plain data
(`chart_overlay_model.hpp`): the tooltip with its crosshair, hover markers, the brush range in raster pixels,
`zoomed` and the reset button's hot state. `OptionsChartRaster::set_overlay(model)` stores it (an equal model
does no work; a changed one invalidates) and `update()` composites `build_chart_overlay(spec, scene, model, text,
w, h)` over the marks and the text, so a hosted surface shows exactly these pixels. `ChartSurface::update()` pushes
the model before every raster update. Clearing the overlay gives back the chart without it byte for byte
(checked by the golden test). A pointer move therefore repaints the chart image, not just a layer: the raster has
no cached base image (a second copy of the pixels would cost memory); the cost is one raster pass per hover change,
which a future cached base layer can remove.

- **Crosshair and markers.** A line chart gets a 1 px vertical hairline at the category and a ring plus a dot in
  the series colour on every datum of a shared tooltip; scatter and bubble get the hairlines where the datum is and
  a dot on the mark; a bar chart highlights the whole category band instead (a hairline through the bars reads
  as noise).
- **Tooltip box.** A rounded box with a shadow, a 1 px border and the surface colour; the title in the muted colour
  on top, then one line per series: swatch, name, and the value right-aligned. It sits 12 px right of and below
  the anchor, flips to the other side when it would leave the raster and is clamped inside it. Without a text
  backend the box is omitted (the crosshair and markers still draw).
- **Legend.** `apply_legend` hands the layout the full entry list (`options.legend.entries`, name, colour,
  hidden), so a hidden series stays clickable: its swatch becomes a ghost (a third of the alpha), its name takes
  the muted colour and a strike line crosses it. The layout returns one hit box per entry (`legend_hits`);
  `ChartInteraction` routes a pointer over one to `legend_hover` (dim the others, when
  `legend.highlight_on_hover`) and a click to `legend_click` (toggle, when `legend.on_item_click` is Toggle),
  and the tooltip hides while the pointer is over the legend. A chart without a controller keeps one entry per
  spec series, as before.
- **Toggle tween.** The filtered spec renumbers the series, so the raster keys its tween records by
  `ChartSeriesSpec::key` (the developer's series index, set by `apply_legend` when anything is hidden) instead of
  the slot: hiding series 0 tweens series 1 to its new place instead of morphing it into slot 0, and showing it
  again grows it in. The leaving series' bars are not drawn while they leave (the others tween around the gap).
  Duration and easing are `animations.dynamic_speed_ms` and `animations.easing`.
- **Reduced motion.** The overlay has no animation of its own (it follows the pointer). The things that do animate
  (the legend toggle, the zoom and reset) run on the tween and viewport that already honour
  `ChartSurface::set_reduced_motion` and `animations.reduced_motion`: the end state at once.
- **Brush.** The selection draws as a wash of the accent colour over the plot between the two edges, a 1 px edge
  line on each side and a grip on each edge. `ChartDragMode::Select` (or `ChartSurfaceHost::drag_*`) sweeps it.
- **Reset zoom.** While the viewport is zoomed a small "Reset zoom" button sits in the top-right of the plot (hot
  state on hover); a click calls `reset_zoom()`, so the zoomed event and the tween behave as the wheel and the
  keyboard do. It needs the text backend (the label); without one there is no button, and `reset_zoom()` stays
  the way back.
- **Themes.** Light and dark come from `options.theme.mode`: surface, border, text, muted text, accent and shadow
  colours of the overlay are constants of the theme (the chart's own palette, not the app's token CSS, since the
  overlay is part of the chart image).

Tests: `chart_overlay` (unit: legend layout and keys, tooltip placement and flip, themes, markers, routing,
reset button, brush, the raster layer, toggle tween and reduced motion) and `chart_overlay_golden` (ThorVG and
NotoSans, `tests/golden/baseline/chart_overlay/`: `tooltips`, `legend`, `brush`, light and dark, plus the
clear-restores-the-chart check).

## Open

The toolbar (zoom in and out, pan and selection mode buttons), pie and donut interaction, a cached base layer so
a pointer move does not re-rasterize the marks, per-point accessibility child nodes, drawing of selected points,
snapping dynamic updates for pan frames (the raster tweens each new window like a data update), a fade for the
leaving series on a toggle, and TSX props for the events.

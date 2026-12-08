# Chart text

Status: implemented for the options chart (bar, scatter, bubble, line, area), 2026-12-08. Pie and donut
keep their own surfaces and labels (issue #1128). Part of the ApexCharts-style parity work tracked in
[`chart-apexcharts-parity.md`](chart-apexcharts-parity.md); the options object is described in
[`chart-options-api.md`](chart-options-api.md).

Charts are retained RGBA images ([`chart-options-api.md`](chart-options-api.md) section 5), and the
path seam they draw through has no text. This note records how words get onto the image, the layout
unit that places them, and the options that control them.

## 1. Decision: glyph runs are composited into the chart image

Two designs were weighed.

| | A. Rasterize glyph runs into the chart image (chosen) | B. Emit positioned runs; the host paints scene text above the image |
| --- | --- | --- |
| Surface contract | unchanged: one retained RGBA8 image per chart | the host must create, update and clip child text nodes per chart |
| Determinism and goldens | the same CPU path as the marks: ThorVG shapes, then integer glyph compositing, bit-exact on every host | goldens need a full scene paint with the GPU glyph atlas (lavapipe), a looser comparison |
| Hot path | redraw on spec change only, like the marks; a static chart idles | a text node set diffed per update, churn on every data change |
| Crispness at DPR | crisp when the raster is in device pixels and `ChartTextContext::scale` is the device pixel ratio (glyphs are rasterized at `size * scale`) | crisp by construction (the atlas rasterizes at the render scale) |
| Wasm and hosted use | works unchanged (CPU rasterizer, no atlas) | needs the text renderer wherever the chart is |
| Accessibility | the surface box is a named `img`; the description carries the title, subtitle, axis titles, every series and value | real text nodes could be read directly, but they would duplicate the description and add per-label tree nodes (hundreds for a busy axis) |
| Selection, find in page | none | possible |

A wins on determinism, golden stability and the retained-image contract, which are the reasons the options
chart was built that way. Its cost is that text is not selectable and does not follow a later scale change
until the raster is rebuilt at the new size; a chart whose raster size follows the device does that anyway.

Accessibility is unchanged and slightly better: the text pixels are part of the `img`, so nothing new
appears in the tree, and `describe_options_chart` now begins with the title and subtitle and ends with the
axis titles (the tick labels and legend names are derived from the same data and already listed). Design B
stays possible without rework: the layout output (`ChartTextLayout::runs`, `OptionsChartScene::data_labels`)
is exactly a positioned run list, so a host that wants live text can paint those runs and skip
`draw_chart_text`.

## 2. Units

| Unit | File | Role |
| --- | --- | --- |
| Number formatter | [`chart_text.hpp`](../../include/tessera/ui/chart/chart_text.hpp) | `format_chart_number`, `format_chart_label`, `chart_tick_decimals` |
| Backend seam | same | `ChartTextBackend`: advance, ascent, descent, `rasterize` to an 8-bit coverage bitmap |
| Compositor | same | `draw_chart_text`: anchor, rotation, source-over into straight-alpha RGBA8 |
| Layout | [`chart_text_layout.hpp`](../../include/tessera/ui/chart/chart_text_layout.hpp) | `layout_chart_text`: margins, plot rectangle, runs, legend swatches |
| Options | [`chart_text_options.hpp`](../../include/tessera/ui/chart/chart_text_options.hpp) | the record fields below |
| Font backend | [`chart_text_font.hpp`](../../include/tessera/ui/chart/chart_text_font.hpp) | HarfBuzz shaping and FreeType glyphs of one face, library `tessera_chart_text` |
| Glue | `src/ui/chart/options_chart_text.cpp` | axis labels from the scene, data labels at the anchors |

`tessera_chart` has no text dependency: the backend is an interface, `OptionsChartConfig::text` names it
(plus the device `scale`), and a null backend draws no text, so every existing chart and golden is unchanged.
Tests use a block-font backend (every code point 0.6 em wide); goldens use the engine face through
`FontChartTextBackend` and the NotoSans fixture, the face the other text goldens use.

Determinism: the formatter is locale-free (fixed notation, separators are options, ASCII minus); layout
is pure (no clock, locale or random state); the compositor decides every byte with integer arithmetic (Q16
rotation, integer source-over), so compiler float contraction cannot change an image. Axis-aligned text
maps pixel to pixel; other rotations sample the coverage bilinearly.

## 3. Pipeline

`build_options_chart_scene(spec, w, h, &text_context)`:

1. build the scene in the plain inset plot (the scale, and so the tick values, do not depend on the plot size);
2. `chart_text_axes`: the bottom and left labels as strings with positions (fractions of the plot);
3. `layout_chart_text`: margins from the title block, legend, axis titles, widest y label and x label
   extent (rotated labels use their rotated box), the plot rectangle that is left, and the runs;
4. build the scene again inside that plot, so bars, marks and gridlines agree with the labels;
5. data labels at the final bar, point and mark anchors; legend swatches become overlay shapes.

A raster too small to leave a 16 px plot keeps the plain plot and no text. `OptionsChartRaster::update()`
rasterizes the shapes, then the overlay swatches, then `draw_chart_text` for the static runs, and for the
data labels once the tween is idle (the bars grow into labels that are already at their final anchors, so
drawing them early would float them over empty space).

## 4. Layout rules

- Axes are positional: `xaxis` is the bottom axis, `yaxis` the left axis, also for a horizontal bar chart,
  where the bottom axis holds the values and the left axis the categories from `xaxis.categories`.
- y labels are right aligned 6 px left of the plot and centred on their tick; bottom labels are 4 px below
  the plot, centred on a category band or tick. Gaps and insets scale with `scale`.
- Rotation (`labels.rotate`, -90..90, clockwise positive, bottom axis only): a rising label ends at its
  tick, a falling one starts at it. The bottom margin grows by the rotated extent.
- Trim: with `trim`, a horizontal category label wider than its band ends in U+2026 to fit; `max_length`
  keeps that many characters first. Left labels trim against 40 percent of the raster width.
- Skip: with `hide_overlapping`, the smallest uniform stride at which the drawn labels keep a gap is used
  (the first label is always kept); off draws all.
- A horizontal run is shifted to stay inside the raster, so an edge tick label is never cut.
- Title and subtitle are aligned to the chart (left, centre, right), above the plot. The legend (top,
  bottom, left, right) lists `series[i].name` (or "Series N") with a square swatch in the series colour;
  horizontal legends wrap to rows and are centred, vertical ones stack and are centred on the plot.
- Axis titles: the y title reads upward (-90) at the left edge, the x title is centred under the labels.
- Data labels: bars take `End` (just outside the value end), `Center` or `Base` (inside); `Auto` is
  Center in a stack. Inside labels that do not fit their bar are dropped and pick a readable colour for
  the series fill. Lines put the label above the point and its marker, scatter above the mark; a gap has
  no label. The value shown is the data value, including in a 100 percent stack.

## 5. Options

| Option | Fields |
| --- | --- |
| `xaxis.labels`, `yaxis.labels` | `show`, `format`, `font_size`, `rotate`, `trim`, `max_length`, `hide_overlapping` |
| `xaxis.title`, `yaxis.title` | `text`, `font_size` |
| `title`, `subtitle` | `text`, `align`, `font_size` |
| `legend` | `show`, `position`, `font_size`, `marker_size` |
| `data_labels` | `enabled`, `format`, `font_size`, `position`, `offset` |
| `format` (`ChartLabelFormat`) | `number`: `decimals` (-1 auto), `thousands`, `compact`, `prefix`, `suffix`, separators; `hook` |

Validation codes (all in `validate_chart_options`): `TESSERA_CHART_FONT_SIZE`, `_NUMBER_FORMAT`,
`_LABEL_ROTATE`, `_LABEL_TRIM`, `_LEGEND`, `_DATA_LABELS` (errors) and `TESSERA_CHART_TEXT_IGNORED`
(warning: rotating the left axis, data labels on a pie).

### Formatter hook for datetime

`ChartLabelFormat::hook` is a plain function `std::string(double value, const void* user)` that replaces the
number format. The time model ([`chart-time-model.md`](chart-time-model.md)) fills it with a date formatter
for a datetime axis; the options record that lowers from IR never sets it. Tick positions for a datetime
axis come from `chart_time_ticks`, not from here.

## 6. Limits and open items

- One face, one weight: the title is not bold. A glyph the face lacks draws as its notdef; there is no
  font fallback or bidi reordering in chart text yet (HarfBuzz shapes each run on its own).
- No wrapping of a long title; it is clipped at the raster edge after the shift.
- Legend toggles, legend hover and tooltips are interaction work (parity doc section 5).
- Pie and donut labels (issue #1128) and the line streaming surface do not use this layout.

## 7. Tests

`chart_text` (formatter, layout), `chart_text_draw` (anchors, exact quarter turns, rotation, blending,
clipping, determinism), `chart_options_text` (scene, axes by type, titles, legend, data labels,
validation, description, raster pixels, scale) and `chart_text_golden` (real font, bit-exact panels in
`tests/golden/baseline/chart_text/`). Function names are listed against each feature in the parity
tracker.

# Chart API coverage matrix

Status: tracker (2026-12-08). This note explains the option-level coverage matrix that compares the
Tessera chart API with the option keys of the public ApexCharts options reference. The reference is a
design reference only: the matrix holds option key names and short notes in our own words, and no
text or code is copied. The feature-level plan stays in
[`chart-apexcharts-parity.md`](chart-apexcharts-parity.md); this note answers a narrower, countable
question: for each option key, can a developer reach it today?

## 1. What the matrix is

[`tools/chart-api-coverage.csv`](../../tools/chart-api-coverage.csv) is the **source of truth for the
counts**. One row is one option key path of the reference options object, for example
`plotOptions.bar.horizontal`, `xaxis.type`, `legend.position` or `states.hover.filter.type`. The
chart types are rows too (`chart.type=line`, `chart.type=heatmap`, ...). Pure container keys (a key
that only groups children) are left out unless the container itself means something, so a count is a
count of settable options.

| Column | Meaning |
| --- | --- |
| `key` | The dotted key path in the reference options, unique in the file. |
| `group` | The top-level group (`chart`, `xaxis`, `legend`, ...); `plotOptions` is split per chart type (`plotOptions.bar`). |
| `our_cpp` | The C++ field or function that carries the option, or `n/a` when there is none. |
| `cpp_status` | `supported`, `partial`, `unsupported` or `na` for the C++ API (`ChartSpec`, `ChartOptions`, and the rasters behind `ChartSurface`). |
| `tsx_status` | The same words for the typed TSX `<Chart type options series />` record props ([ADR-103](../../decisions/ADR-103-record-typed-component-props.md), `packages/tessera-ui/Chart.tsx`, `include/tessera/ui/chart/chart_record.hpp`). |
| `evidence` | A test file and, where it helps, the symbol. Required for `supported` and `partial`. |
| `note` | Why a key is partial, unsupported or not applicable; the TSX spelling when it differs; a blocker issue number when one exists. |

Status words:

- **supported**: the option exists, is applied, and a test covers it.
- **partial**: part of the option exists (fewer values, a coarser form, only one chart type, or only on
  a layout unit that no surface draws yet). The note says which part.
- **unsupported**: nothing reads the key. The note says why (planned, engine gap, issue number).
- **na**: deliberately not applicable, because it is browser-only (DOM class hooks, SVG or HTML
  injection, CSP nonce, DOM resize plumbing, print layout). The note must say why, and `na` is the
  same in both status columns.

`tsx_status` can never be ahead of `cpp_status`: the record converter (`chart_spec_from_records`)
only fills a `ChartSpec`, so a key the C++ side does not read cannot be reached from TSX. Callbacks
(formatters, event handlers) cannot live in a plain-data record, so they are C++-only at best.

## 2. How the matrix is checked

[`scripts/chart_api_coverage.py`](../../scripts/chart_api_coverage.py) validates the file and prints
counts per group and in total, for C++ and for TSX, with a percentage. It fails (exit code 1) only
when the file is malformed:

- the header is not exactly the seven columns;
- a key is empty or duplicated, or its `group` is not the key's top-level group;
- a status is not one of the four words;
- a `supported` or `partial` row has no evidence;
- an `na` row has no note, or is `na` in only one column;
- TSX is `supported` or `partial` while C++ is not;
- `our_cpp` is empty (write `n/a`).

Low coverage is never an error. The percentages exclude `na` rows: the "supported %" is supported
keys over applicable keys, and "supported + partial %" adds the partial ones. The script is a gate in
[`scripts/gates.py`](../../scripts/gates.py) (`chart-api-coverage`), and its self-tests are
`scripts/tests/test_chart_api_coverage.py`.

```text
python -B scripts/chart_api_coverage.py                 # validate and print the counts
python -B scripts/chart_api_coverage.py --markdown      # the totals table below
python -B scripts/chart_api_coverage.py --unsupported   # every C++-unsupported key with its note
python -B scripts/gates.py --only chart-api-coverage
```

## 3. How to update it

1. **When a chart option lands**, find its row (search the CSV for the key; the keys follow the
   reference spelling, not ours) and change the statuses in the same commit as the code and its test.
   Cite the test file in `evidence` and the C++ symbol in `our_cpp`. If the option also reaches the
   TSX record (a new member of `ChartOptionsRec` in `Chart.tsx` with its mapping in
   `chart_spec_from_records`), set `tsx_status` and say the TSX spelling in the note.
2. **Verify, do not guess.** A status comes from the code and a test, not from a doc claim: read the
   header (`include/tessera/ui/chart/*.hpp`), the converter, and the test that sets the field. If the
   option exists only on a layout unit (for example `layout_heatmap`) and no surface draws it, mark
   it `partial` or say so in the note.
3. **A new reference key** (the reference grows between releases) is a new row, `unsupported` until
   someone implements it. Do not delete rows for options we do not plan to build; the matrix counts
   them on purpose.
4. **Blockers**: put the issue number in the note (`#1309` for image fills, for example), so the
   unsupported list below can be read as a work list.
5. Run `python -B scripts/chart_api_coverage.py` and paste the new totals into section 4 of this
   note (the table is the `--markdown` output).

The tracker [`chart-apexcharts-parity.md`](chart-apexcharts-parity.md) stays the plan by feature
group; when its text and the CSV disagree about a count, the CSV wins.

## 4. Current totals

Generated from the CSV on 2026-12-09 (`--markdown`). The CSV has 1418 rows: the reference options
(including the newer plugin-style groups of the current reference), the chart type values, and the
`geo` group, the map family's own record (not a reference group; it is counted so the TSX side of
[`chart-map-family.md`](chart-map-family.md) is tracked here).

| Group | Keys | C++ sup | C++ part | C++ unsup | C++ na | TSX sup | TSX part | TSX unsup |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `annotations` | 152 | 38 | 7 | 98 | 9 | 0 | 0 | 143 |
| `chart` | 262 | 48 | 18 | 185 | 11 | 14 | 15 | 222 |
| `colors` | 1 | 1 | 0 | 0 | 0 | 1 | 0 | 0 |
| `dataLabels` | 37 | 3 | 0 | 34 | 0 | 1 | 0 | 36 |
| `fill` | 21 | 6 | 4 | 11 | 0 | 2 | 0 | 19 |
| `forecastDataPoints` | 4 | 0 | 0 | 4 | 0 | 0 | 0 | 4 |
| `geo` | 29 | 28 | 1 | 0 | 0 | 29 | 0 | 0 |
| `grid` | 18 | 2 | 1 | 15 | 0 | 2 | 1 | 15 |
| `labels` | 1 | 0 | 1 | 0 | 0 | 0 | 1 | 0 |
| `legend` | 34 | 6 | 0 | 27 | 1 | 2 | 0 | 31 |
| `markers` | 22 | 1 | 1 | 20 | 0 | 1 | 1 | 20 |
| `noData` | 9 | 2 | 1 | 6 | 0 | 0 | 0 | 9 |
| `plotOptions.area` | 1 | 0 | 0 | 1 | 0 | 0 | 0 | 1 |
| `plotOptions.bar` | 43 | 6 | 4 | 33 | 0 | 3 | 0 | 40 |
| `plotOptions.boxPlot` | 17 | 0 | 5 | 12 | 0 | 0 | 0 | 17 |
| `plotOptions.bubble` | 5 | 0 | 0 | 5 | 0 | 0 | 0 | 5 |
| `plotOptions.candlestick` | 4 | 0 | 2 | 2 | 0 | 0 | 0 | 4 |
| `plotOptions.heatmap` | 31 | 9 | 2 | 20 | 0 | 0 | 0 | 31 |
| `plotOptions.histogram` | 6 | 0 | 0 | 6 | 0 | 0 | 0 | 6 |
| `plotOptions.icicle` | 20 | 0 | 0 | 20 | 0 | 0 | 0 | 20 |
| `plotOptions.line` | 4 | 0 | 0 | 4 | 0 | 0 | 0 | 4 |
| `plotOptions.pie` | 54 | 3 | 1 | 50 | 0 | 0 | 0 | 54 |
| `plotOptions.polarArea` | 6 | 0 | 2 | 4 | 0 | 0 | 0 | 6 |
| `plotOptions.radar` | 8 | 0 | 1 | 7 | 0 | 0 | 0 | 8 |
| `plotOptions.radialBar` | 127 | 7 | 10 | 109 | 1 | 0 | 0 | 126 |
| `plotOptions.scatter` | 5 | 0 | 0 | 5 | 0 | 0 | 0 | 5 |
| `plotOptions.streamgraph` | 12 | 0 | 0 | 12 | 0 | 0 | 0 | 12 |
| `plotOptions.sunburst` | 17 | 0 | 0 | 17 | 0 | 0 | 0 | 17 |
| `plotOptions.treemap` | 115 | 0 | 10 | 102 | 3 | 0 | 0 | 112 |
| `plotOptions.violin` | 27 | 0 | 0 | 27 | 0 | 0 | 0 | 27 |
| `plotOptions.waterfall` | 8 | 0 | 0 | 8 | 0 | 0 | 0 | 8 |
| `responsive` | 2 | 1 | 1 | 0 | 0 | 0 | 0 | 2 |
| `series` | 68 | 3 | 2 | 63 | 0 | 2 | 2 | 64 |
| `states` | 9 | 9 | 0 | 0 | 0 | 0 | 0 | 9 |
| `stroke` | 27 | 4 | 0 | 23 | 0 | 3 | 0 | 24 |
| `subtitle` | 10 | 3 | 0 | 7 | 0 | 2 | 0 | 8 |
| `theme` | 11 | 1 | 0 | 10 | 0 | 1 | 0 | 10 |
| `title` | 10 | 3 | 0 | 7 | 0 | 2 | 0 | 8 |
| `tooltip` | 33 | 4 | 1 | 27 | 1 | 3 | 0 | 29 |
| `xaxis` | 91 | 12 | 4 | 72 | 3 | 5 | 1 | 82 |
| `yaxis` | 57 | 14 | 4 | 37 | 2 | 5 | 1 | 49 |
| **Total** | 1418 | 214 | 83 | 1090 | 31 | 78 | 22 | 1287 |

C++: 15.4% supported, 21.4% supported or partial, of 1387 applicable keys.

TSX: 5.6% supported, 7.2% supported or partial, of 1387 applicable keys.

How to read the totals: the reference options object is much larger than the part of it that is
visual and portable. The largest unsupported blocks are per-sub-option styling of radialBar and treemap, annotation extras
(dragging, offsets, events), toolbar, locale and other browser-shell features, chart types that have no
layout unit yet, and per-element style overrides (font family, weight, colour, offsets) that Tessera takes
from its theme tokens on purpose ([ADR-063](../../decisions/ADR-063-browser-matching-user-agent-defaults.md): the browser look by default, measured, not eyeballed). Note that the share
of keys is not the share of what developers use: the common options (`xaxis`, `yaxis`, `legend`, `stroke`, `fill`,
`states`, bar, line, area and scatter plot options) are the ones with the highest coverage.

### 4.1 C++ and TSX are different columns

The C++ column counts what `ChartSpec` and the rasters read. The TSX column counts what
`ChartOptionsRec` and `chart_spec_from_records` carry today: axes (show, min, max, tickAmount,
categories, title), bar (horizontal, stacked, stackType, columnWidth, groupGap, borderRadius), legend
(show, position), data labels (enabled), tooltip (enabled, shared, followCursor), grid, stroke
(width, curve, dashArray), markers (size, shape), fill (type, opacity), theme mode, animations
(enabled, speed, delay, gradually, dynamic), title, subtitle and colours. Two spellings differ from
the reference and are noted per row: Tessera has `options.bar` where the reference has
`plotOptions.bar`, and `options.animations` where it has `chart.animations`.

Gaps that matter most for TSX, in order of how much a record member would unlock:

1. `states`, `annotations`, `responsive`, `noData` and `zoom` / `selection` exist in C++ and have tests,
   but are not in the record (the converter lists them as "not yet" in the parity tracker).
2. Pie, donut and the polar types convert to a `ChartSpec`, but `ChartSurface::make_options` refuses
   them (`TESSERA_CHART_TYPE_UNSUPPORTED`), and `options.polar` is not in the record. The developer
   class creates the raster (`make_pie`, `make_polar`).
3. Heatmap, treemap, box plot, range bar and area, and candlestick have own rasters and layout units and
   no `ChartType`, so TSX cannot name them.
4. Text styling fields (`font_size`, label `rotate`, number formats) exist in C++ and are not in the record.

## 5. Unsupported keys and their blockers

The full list is `--unsupported` (1098 keys). Grouped by cause, with examples:

### 5.1 Chart types with no layout or raster yet

`chart.type=mixed` (a mixed line, column and area chart on shared or separate scales; planned in the parity
tracker), `violin`, `histogram`, `waterfall`, `streamgraph`, `sunburst`, `icicle`: no layout unit. Their
`plotOptions.<type>.*` keys (90 keys) are unsupported for that reason. Synced charts (`chart.group`) and linked
brush targets (`chart.brush.target`) wait for a shared selection state between two surfaces.

### 5.2 Engine and asset gaps

- **Image fills** (`fill.image.*`, 3 keys; `url()` in `background-image` is not supported): #1309.
- **Drop shadows** (`chart.dropShadow.*`, `dataLabels.dropShadow.*`, `hollow.dropShadow.*`): per-path
  shadows need a layer per series (`filter: drop-shadow()` and `box-shadow` already work on boxes).
- **Multi-stop and radial gradients** (`fill.gradient.colorStops.*`, `stops`): the gradient is stepped bands
  between two stops, because the path seam has no gradient paint ([`chart_gradient.hpp`](../../include/tessera/ui/chart/chart_gradient.hpp)).
- **Forecast dashes** (`forecastDataPoints.*`, 4 keys): a dash style per segment range is planned.
- **Per-series stroke and fill colours** (`stroke.colors`, `fill.colors`, `markers.colors`,
  `series.color`): series colours come from `options.colors` and the theme palette.

### 5.3 Browser-shell features with no counterpart yet

- **Toolbar** (`chart.toolbar.*`, 31 keys): there is no toolbar. Zoom, selection and export are API calls
  (`ChartViewport`, `chart_to_svg`, `chart_to_csv`, the PNG export), not buttons.
- **Locales** (`chart.locales.*`, 27 keys): number text uses one invariant format.
- **Context menu, ink, measure, link, history, perspectives, layers** (50 keys): not implemented.
- **Events** (29 keys): C++ has `click`, `mouseMove`, `legendClick`, `dataPointSelection`, `zoomed`,
  `selection` ([`chart_events.hpp`](../../include/tessera/ui/chart/chart_events.hpp)); the rest are not exposed.

### 5.4 Styling overrides Tessera takes from the theme

Font family, weight and colour on titles, labels, legends and tooltips; borders, tick marks and offsets on
axes; legend alignment, floating and item margins; tooltip themes, arrows and custom renderers; marker
colours, stroke and per-point markers; grid border colour, column stripes and padding. Colours and fonts
follow the theme tokens and the text backend by default. A subset (font size, number format, dash arrays,
row stripes) is supported. Anything left is a candidate when a sample needs it.

### 5.5 Per-type sub-options

- **radialBar** (109 unsupported keys): target markers, ticks, the needle and its animation, band label and
  style sub-options, hollow image, order inversion. The ring, track opacity, hollow size, start and end angle,
  min and max, round caps and gauge threshold bands exist ([`chart_polar_options.hpp`](../../include/tessera/ui/chart/chart_polar_options.hpp)).
- **treemap** (102 unsupported keys): shading, per-level and parent styling and tooltips, nested drill levels,
  gradient colour scale and legend. Squarified layout, nested groups, drill-down and breadcrumb exist.
- **heatmap** (20): cell shape and radius, gradient legend, range text colour. Range and sequential scales exist.
- **pie and donut** (50): end angle, outline, external labels, donut centre labels and total, radius offsets.
  Start angle, hole size and slice gap exist.
- **bar** (33): distributed colours, dumbbell, 3D funnel, colour ranges, background bars, stack totals, label
  overflow. Orientation, widths, rounding, stacking and label position exist.
- **annotations** (98 unsupported keys): dragging, offsets, ids, scope, axis index, label borders, annotation events.
  Lines, bands, point markers, text and bitmap images exist.
- **axes** (xaxis 72, yaxis 40): opposite and reversed value axes, several value axes (a mixed chart needs
  them), log scale on the options chart (the stock chart has one), step size, datetime formatters,
  crosshair styling, axis tooltips.
- **series** (64): per-series type, colour, group, hidden, z-order, parsing, per-point fill, goals, children.

## 6. What the numbers do not say

- A key can be `supported` for a layout unit and still not be drawn by a ChartSpec surface. The note says so, and
  `chart.type=*` rows mark the types with their own raster as `partial`.
- The reference key list was read from the public options pages and the public type declarations. Both
  contain keys that are plugin-style (ink, measure, link, history); they are counted so the matrix stays complete.
- Evidence names a test file for the area, not always the single test function; the symbol in `our_cpp`
  and the file together locate it.

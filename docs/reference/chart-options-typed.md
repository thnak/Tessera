# Chart options, typed

Status: reference (2026-12-10). This note is the **typed public surface** of the chart options
object. The normative design is [`chart-options-api.md`](../design/chart-options-api.md), the
feature plan is [`chart-apexcharts-parity.md`](../design/chart-apexcharts-parity.md), and the
exhaustive key-by-key status is [`tools/chart-api-coverage.csv`](../../tools/chart-api-coverage.csv)
(explained by [`chart-api-coverage.md`](../design/chart-api-coverage.md)). Where a count here and the
CSV disagree, the CSV wins.

## 1. What this is, and what it is not

The reference options object is the public `ApexOptions` interface of **ApexCharts 5.x** (reviewed
at `10db4c7176b2b08116c4bd71c97013f430710062`, 2026-12-08, from
<https://github.com/apexcharts/apexcharts.js>, `types/apexcharts.d.ts`). ApexCharts is a **design
reference only**, like Astryx in [ADR-064](../../decisions/ADR-064-astryx-style-component-system.md):

- No ApexCharts code, documentation prose, examples, default palettes or assets are copied, and no
  ApexCharts package is a dependency. ApexCharts is dual-licensed (commercial above a revenue
  threshold, with embedding and competing-product restrictions); an independent implementation of
  the same *option names and shapes* does not carry those terms, but confirm with counsel before a
  wide public release ([`chart-apexcharts-parity.md`](../design/chart-apexcharts-parity.md) section 8).
- What Tessera takes is the **shape of the public API**: group names, option names, closed value
  sets and defaults, expressed as Tessera's own typed records. Every value the reference accepts as
  a JavaScript function, DOM node, CSS class hook or arbitrary object is either typed as data or
  deliberately `na`.

## 2. Why typed records, not a free-form object

The reference accepts one large JavaScript object. Tessera cannot, and should not:

1. **No JS at runtime** ([ADR-024](../../decisions/ADR-024-native-first-boundaries.md)). A chart is
   authored in TSX and compiled; there is no place to evaluate an arbitrary object expression.
2. **The TSX subset accepts a record literal, not an object expression** ([ADR-103](../../decisions/ADR-103-record-typed-component-props.md)).
   A prop whose type is a record lowers to an IR `record` value and then to plain C++ data. A prop
   typed `any`, a spread, a computed key or a function member cannot cross that boundary.
3. **Unknown keys must not pass silently.** In a free object a typo is ignored at runtime; in a
   typed record it is a build error or a `TESSERA_CHART_RECORD_VALUE` diagnostic with a path.
4. **Closed values belong in the type.** `stackType: "100"`, `curve: "smooth"` or
   `legend.position: "left"` are unions, so the compiler rejects `"100%"`, `"smoth"` or `"middle"`
   before a pixel is drawn.
5. **Defaults live in one place.** The record omits a member to take the C++ default, so a TSX
   author and a C++ author get the same numbers ([`chart_options.hpp`](../../include/tessera/ui/chart/chart_options.hpp)).

The cost is that the typed surface is smaller than the reference. That gap is tracked, not hidden:
the CSV marks each key `supported`, `partial`, `unsupported` or `na`, and `tsx_status` can never be
ahead of `cpp_status` because the TSX record only fills a C++ `ChartSpec`.

## 3. The lowering path

```text
<Chart type series options />          TSX, typed record props (ChartOptionsRec, ChartSeriesRec)
        │  record literal in the IR
        ▼
IR `record` value                     docs/specs/ir-v1-expr.md
        ▼
chart_spec_from_records               include/tessera/ui/chart/chart_record.hpp
        ▼
ChartSpec { type, series, options }   include/tessera/ui/chart/chart_options.hpp
        ▼
validate_chart_options                TESSERA_CHART_* diagnostics, path + severity
        ▼
ChartSurface::make_options            the raster; refuses a type it cannot draw
```

A `Chart` today carries `label`, `id`, optional `type`, optional `options: ChartOptionsRec`, and
optional `series: ChartSeriesRec[]` ([`Chart.tsx`](../../packages/tessera-ui/Chart.tsx)). Omitted
members keep the C++ defaults. A member the converter does not know is a
`TESSERA_CHART_RECORD_VALUE` warning and is ignored; an invalid closed value in a known member is
the same code.

## 4. Root shape

```tsx
<Chart
  label="Quarterly revenue"
  id="revenue"
  type="bar"
  series={[{ name: "Revenue", data: [10, -5, 20] }]}
  options={{
    xaxis: { categories: ["Q1", "Q2", "Q3"] },
    yaxis: { min: -10, max: 20, tickAmount: 6 },
    bar: { horizontal: false, stacked: false, stackType: "100" },
    legend: { show: true, position: "bottom" },
    tooltip: { shared: true },
  }}
/>
```

The reference's root `ApexOptions` has 27 groups. Tessera maps them as below; `plotOptions.<type>`
is flattened to the type's own group (`options.bar` for `plotOptions.bar`), and `chart.animations`
becomes `options.animations` — two deliberate spelling differences, noted per row in the CSV.

| Reference group | Tessera typed member | C++ carrier | TSX |
|---|---|---|---|
| `series` | `ChartSeriesRec[]` | `ChartSpec::series` | supported (`name`, `data`, `points`; map `regions`, `flows`; Sankey `nodes`, `links`, section 5.6) |
| `chart` | `type` prop + `options.*` | `ChartSpec::type`, `ChartOptions` | partial (`type`; some `chart.*` keys) |
| `xaxis` | `options.xaxis: ChartAxisRec` | `ChartXAxisOptions` | partial |
| `yaxis` | `options.yaxis: ChartAxisRec` | `ChartYAxisOptions` | partial |
| `plotOptions` | `options.bar`, `options.polar`, `options.sankey` | `ChartBarOptions`, `ChartPolarOptions`, `SankeyChartOptions` | partial (`bar`, `sankey`) |
| `stroke` | `options.stroke: ChartStrokeRec` | `ChartStrokeOptions` | partial |
| `fill` | `options.fill: ChartFillRec` | `ChartFillOptions` | partial |
| `markers` | `options.markers: ChartMarkersRec` | `ChartMarkerOptions` | partial |
| `legend` | `options.legend: ChartLegendRec` | `ChartLegendOptions` | partial |
| `dataLabels` | `options.dataLabels` | `ChartDataLabelsOptions` | partial (`enabled`) |
| `tooltip` | `options.tooltip: ChartTooltipRec` | `ChartTooltipOptions` | partial |
| `grid` | `options.grid: ChartGridRec` | `ChartGridOptions` | partial |
| `states` | `options.states` | `ChartStatesOptions` | unsupported |
| `annotations` | `options.annotations` | `ChartAnnotations` | unsupported |
| `responsive` | `options.responsive` | `ChartResponsiveRule[]` | unsupported |
| `noData` | `options.noData` | `ChartNoDataOptions` | unsupported |
| `theme` | `options.theme: ChartThemeRec` | `ChartThemeOptions` | partial (`mode`) |
| `title`, `subtitle` | `options.title`, `options.subtitle` | `ChartTitleOptions` | partial |
| `colors` | `options.colors: string[]` | `ChartOptions::colors` | supported |
| `animations` (ref `chart.animations`) | `options.animations` | `ChartAnimationOptions` | partial |
| `labels` | — | — | unsupported (category labels) |
| `parsing` | — | — | na (data is already typed) |
| `forecastDataPoints` | — | — | unsupported |
| `drilldown`, `trellis`, `highlightFilter`, `plugins` | — | — | unsupported (plugin features) |

## 5. Typed groups

The tables below list the typed fields a TSX author can set today or that the C++ record already
carries. "TSX" says whether the field is in `ChartOptionsRec`; a field marked C++ only is reachable
from a developer-owned `ChartSpec` but not yet from TSX.

### 5.1 `xaxis` / `yaxis` (`ChartAxisRec`)

| Field | Type | Default | C++ | TSX |
|---|---|---|---|---|
| `show` | `boolean` | `true` | `show` | yes |
| `min`, `max` | `float` | unset → nice scale | `min`, `max` (optional) | yes |
| `tickAmount` | `int` (2..20) | `6` | `tick_amount` | yes |
| `categories` | `string[]` | empty | `categories` | yes |
| `title` | `string` | `""` | `title` | yes |
| `reversed` | `boolean` | `false` | `reversed` | C++ |
| `opposite` | `boolean` | `false` | `opposite` | C++ |
| `scale` | `"linear" \| "log"` | `"linear"` | `scale` (y only) | C++ |
| `logBase` | `float` | `10` | `log_base` (y only) | C++ |
| `tickPlacement` | `"between" \| "on"` | `"between"` | `tick_placement` | C++ |

The reference allows `type: "category" | "datetime" | "numeric"`. Tessera infers the axis from the
series shape and the presence of `categories`; a `datetime` axis takes epoch seconds and is drawn by
the shared time model ([`chart-time-model.md`](../design/chart-time-model.md)).

### 5.2 `bar` (reference `plotOptions.bar`)

| Field | Type | Default | C++ | TSX |
|---|---|---|---|---|
| `horizontal` | `boolean` | `false` | `horizontal` | yes |
| `stacked` | `boolean` | `false` | `stacked` | yes |
| `stackType` | `"normal" \| "100"` | `"normal"` | `stack_type` (`ChartStackType`) | yes (typed `string` today) |
| `columnWidth` | `float` percent (1..100) | `70` | `column_width` | yes |
| `groupGap` | `float` (0..0.95) | `0` | `group_gap` | yes |
| `borderRadius` | `float` | `0` | `border_radius` | yes |
| `borderRadiusApplication` | `"end" \| "around"` | `"end"` | `border_radius_application` | C++ |
| `borderRadiusWhenStacked` | `"last" \| "all"` | `"last"` | `border_radius_stacked` | C++ |
| `distributed` | `boolean` | `false` | `distributed` | C++ |

### 5.3 `stroke`, `fill`, `markers`

| Group | Field | Type | Default |
|---|---|---|---|
| `stroke` | `width` | `float` | `2` |
| `stroke` | `curve` | `"straight" \| "smooth" \| "monotone" \| "stepline"` | `"straight"` |
| `stroke` | `dashArray` | `float[]` (up to 8) | empty |
| `stroke` | `cap` | `"butt" \| "square" \| "round"` | `"butt"` |
| `fill` | `type` | `"solid" \| "gradient" \| "pattern"` | `"solid"` |
| `fill` | `opacity` | `float` (0..1) | unset → per type |
| `fill` | `gradient.direction` | `"vertical" \| "horizontal"` | `"vertical"` |
| `fill` | `gradient.from/toOpacity` | `float` | `0.9` / `0.15` |
| `fill` | `pattern` | `"verticalLines" \| "horizontalLines" \| "slantedLines" \| "squares" \| "circles"` | — |
| `markers` | `shape` | `"circle" \| "square" \| "diamond" \| "triangle" \| "cross"` | `"circle"` |
| `markers` | `size` | `float` (`0` hides) | `0` |

The reference's `fill.image` (a URL), multi-stop and radial gradients are `unsupported`: the path
seam has no gradient paint and `url()` in `background-image` is not supported (#1309).

### 5.4 `legend`, `tooltip`, `dataLabels`, `grid`

| Group | Field | Type | Default |
|---|---|---|---|
| `legend` | `show` | `boolean` | `true` |
| `legend` | `position` | `"top" \| "bottom" \| "left" \| "right"` | `"bottom"` |
| `legend` | `fontSize`, `markerSize` | `float` | `12`, `10` |
| `legend` | `onItemClick` | `"toggle" \| "none"` | `"toggle"` |
| `legend` | `highlightOnHover` | `boolean` | `true` |
| `tooltip` | `enabled`, `shared`, `followCursor`, `fixed` | `boolean` | `true`, `false`, `false`, `false` |
| `tooltip` | `fixedX`, `fixedY` | `float` | `0` |
| `dataLabels` | `enabled` | `boolean` | `false` |
| `dataLabels` | `position` | `"auto" \| "end" \| "center" \| "base"` | `"auto"` |
| `dataLabels` | `offset`, `fontSize` | `float` | `4`, `11` |
| `grid` | `show`, `rowStripes` | `boolean` | `true`, `false` |
| `grid` | `strokeDashArray` | `float[]` | empty |

### 5.5 `states`, `annotations`, `responsive`, `noData` (C++ only today)

| Group | Field | Type | Default |
|---|---|---|---|
| `states` | `hover.filter` | `"none" \| "lighten" \| "darken"` | `"none"` |
| `states` | `hover.dimOthers` | `boolean` | `false` |
| `states` | `active.filter` | `"none" \| "lighten" \| "darken"` | `"none"` |
| `annotations` | `yaxis[]`, `xaxis[]` | typed annotation records | empty |
| `annotations` | `points[]`, `texts[]`, `images[]` | typed annotation records | empty |
| `responsive` | `[]` | `{ maxWidth, options }` records, resolved once per build | empty |
| `noData` | `text`, `align`, `verticalAlign` | `string`, `"left" \| "right" \| "center"`, `"top" \| "middle" \| "bottom"` | — |
| `animations` | `enabled`, `speed`, `delay`, `gradually`, `dynamic` | `boolean`, `int` ms, `int` ms, `boolean`, `boolean` | `false`, `800`, `0`, `true`, `true` |

`animations` is **off by default** in Tessera, unlike the reference: an animating chart must be
driven by the fixed-step clock, and a golden or headless test that never advances would otherwise
stay on the first frame ([`chart-options-api.md`](../design/chart-options-api.md) section 4).

### 5.6 Sankey: `type: "sankey"`, series `nodes` and `links`, `sankey`

A Sankey diagram is a companion type with its own raster, like the maps: `chart_spec_from_records`
does not read it. `sankey_spec_from_records` ([`chart_sankey_record.hpp`](../../include/tessera/ui/chart/chart_sankey_record.hpp))
maps the same `Chart` props to a `SankeySpec` for `ChartSurface::make_sankey`
([`sankey_chart.hpp`](../../include/tessera/ui/chart/sankey_chart.hpp)); the
[`SankeyChart`](../specs/components/SankeyChart.md) frame hosts the surface. The data is in the
series (every series' nodes and links, concatenated); the diagram options are in `options.sankey`.

```tsx
<Chart label="Budget" id="budget" type="sankey"
  series={[{ name: "Budget",
    nodes: [{ id: "wages", label: "Wages" }, { id: "budget", color: "#facc15" }, { id: "rent" }],
    links: [{ source: "wages", target: "budget", value: 60 }, { source: "budget", target: "rent", value: 35 }] }]}
  options={{ sankey: { align: "left", nodeWidth: 12, showValues: true }, theme: { mode: "dark" } }} />
```

| Record | Field | Type | Default | C++ |
|---|---|---|---|---|
| `ChartSankeyNodeRec` | `id` | `string` | required | `SankeyNode::id` |
| `ChartSankeyNodeRec` | `label` | `string` | the id | `SankeyNode::label` |
| `ChartSankeyNodeRec` | `color` | `string` colour | `options.colors` cycled by node index, else the theme palette | `SankeyNode::color` |
| `ChartSankeyLinkRec` | `source`, `target` | `string` node ids | required | `SankeyLink` |
| `ChartSankeyLinkRec` | `value` | `float` (finite, >= 0) | required | `SankeyLink::value` |
| `sankey` | `align` | `"left" \| "right" \| "center" \| "justify"` | `"justify"` | `align` |
| `sankey` | `nodeWidth`, `nodePadding` | `float` px | `16`, `8` | `node_width`, `node_padding` |
| `sankey` | `loops` | `boolean` | `false` | `loop_back_edges` |
| `sankey` | `gradient` | `boolean` | `true` | `gradient` |
| `sankey` | `linkOpacity` | `float` (0..1) | `0.5` | `link_opacity` |
| `sankey` | `showValues` | `boolean` | `false` | `show_values` |

Shared groups read by the Sankey: `theme.mode` (text and tooltip colours), `tooltip.enabled` (the
hover readout), `dataLabels.enabled` (node labels, on by default for a Sankey), `animations` (naming
the group turns the update and hover tween on; `speed` is the update duration) and `colors`. Data
the layout drops (unknown or duplicate ids, self links, bad values, cycle back edges) and option
values out of range are Warning diagnostics (`validate_sankey_spec`); a node colour that does not
parse is `TESSERA_CHART_RECORD_VALUE` and keeps the palette colour.

## 6. Rules for a typed option

- **Closed value sets are unions, never free strings.** The current TSX uses `string` for
  `stackType`, `legend.position`, `stroke.curve`, `markers.shape`, `fill.type` and `theme.mode`
  with a comment naming the values; these become literal unions as the record matures. Until then
  an unknown value is a `TESSERA_CHART_RECORD_VALUE` diagnostic, not a silent fall-through, because
  the converter validates before it maps.
- **Absent is not `null`.** An omitted member takes the C++ default. `null` is accepted only where
  the reference uses it to switch a feature off (`trellis: null`); Tessera spells "off" with the
  typed default (`enabled: false`) instead.
- **Numbers carry ranges.** `tickAmount` is 2..20, a bar width 1..100, `groupGap` 0..0.95, opacity
  0..1, animation times 0..60 000 ms; out-of-range is an Error diagnostic.
- **No functions in a record.** A formatter or event handler is a callback, and a callback cannot
  live in plain data. Formatting is a typed `ChartLabelFormat` in C++ (number format, decimals,
  prefix/suffix) or the C++ callback hook; events are typed C++ handlers
  ([`chart_events.hpp`](../../include/tessera/ui/chart/chart_events.hpp)). A TSX `formatter={...}`
  is `na`.
- **No DOM, CSS-class or HTML-injection keys.** `cssClass`, `injectStyleSheet`, `nonce`,
  `renderer`, `redrawOnWindowResize` and the other browser-shell keys are `na`: they have no native
  counterpart and theming comes from tokens ([ADR-063](../../decisions/ADR-063-browser-matching-user-agent-defaults.md)).
- **Spelling follows Tessera where the model differs.** `plotOptions.bar` → `options.bar`,
  `chart.animations` → `options.animations`, `columnWidth` stays camelCase only in TSX and maps to
  `column_width` in C++. The CSV's `note` column records each rename.

## 7. Diagnostics

Validation is pure and never throws; `ChartSurface::make_options` turns an Error into a refusal
(old spec kept) and a Warning into a drawn chart with the warning recorded.

| Code | Severity | Example |
|---|---|---|
| `TESSERA_CHART_RECORD_VALUE` | Warning | an unknown member or a bad closed value in the TSX record |
| `TESSERA_CHART_TYPE_UNSUPPORTED` | Error | `make_options` asked to draw pie, donut or a polar type |
| `TESSERA_CHART_ANIMATION` | Error | a time that is negative, non-finite or over 60 000 ms |
| `TESSERA_CHART_FILL`, `_FILL_IGNORED` | Error / Warning | a bad fill type; a pattern the type cannot draw |
| `TESSERA_CHART_STROKE`, `_DASH_ARRAY`, `_MARKER`, `_BAR_RADIUS` | Error | a width, dash entry, marker or radius out of range |
| `TESSERA_CHART_FONT_SIZE`, `_NUMBER_FORMAT`, `_LABEL_ROTATE`, `_LABEL_TRIM`, `_LEGEND`, `_DATA_LABELS` | Error / Warning | text options out of range or ignored |
| `TESSERA_CHART_*` axis and series codes | Error / Warning | no series, a forced range with min ≥ max, a category count mismatch |

The full list with tests is in [`chart-options-api.md`](../design/chart-options-api.md) and the
`validation` test functions of the chart suite.

## 8. Coverage and gaps

The 27 reference groups expand to 1 418 option-key rows (chart types included). The current totals
(2026-12-09) are 214 C++ supported, 83 partial, 1 090 unsupported and 31 `na`; TSX is 78 supported
and 22 partial. The unsupported blocks, with their causes, are grouped in
[`chart-api-coverage.md`](../design/chart-api-coverage.md) section 5: chart types with no raster,
engine/asset gaps (image fill, per-path shadows, multi-stop gradients), browser-shell features
(toolbar, locales, contexts), and styling overrides Tessera takes from theme tokens on purpose.

A row moves to `supported` only with a test, and a TSX row only when the member exists in
`ChartOptionsRec` **and** the converter maps it. Adding a typed group is: append a record type to
`Chart.tsx`, add its mapping line to `chart_spec_from_records`, and update the CSV row and this
table in the same commit.

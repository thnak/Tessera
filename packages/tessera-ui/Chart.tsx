// SPDX-License-Identifier: MIT

// `Chart`, the options-object chart of the Instrument library (docs/design/chart-options-api.md).
// The author-facing model is ApexCharts' `<Chart type options series />`; the subset cannot carry
// that object, and it cannot draw a dynamic path either, so the component is the frame plus ONE
// empty surface box (`id`) that a `ChartSurface` fills at run time. The chart's type, series and
// options are a C++ `ChartSpec` (chart_options.hpp) in the developer-owned class (ADR-040): it
// creates the surface with `ChartSurface::make_options` (bar, scatter, bubble; the spec is
// validated and bad options are diagnostics, not a crash) and registers it with the app's
// `ChartSurfaceHost` through `attach_by_id(root, id, surface)`. `surface.set_spec(next)` swaps the
// data or options. Until a surface is attached the box is empty.
//
// `id` must be unique in the scene and non-empty to be attachable. The surface box is 360 by 220
// px; size the `OptionsChartConfig` to it. Parts: `tchartx`, `tchartx-surface` from `chart.css`.
//
// Accessibility: the chart is a `group` named by `label`; the surface box becomes an `img` whose
// name is `label` and whose value text lists every series with its per-point values, set by the
// host from the spec.

// ADR-103: the options object as a typed record prop. `<Chart label id type="bar" series={[...]}
// options={{ ... }} />` lowers to aggregates the generated base keeps (`options()`, `series()`,
// `type()`), and `chart_spec_from_records` (tessera/ui/chart/chart_record.hpp) turns them into a
// `ChartSpec` for `ChartSurface::make_options` / `set_spec`. Fields are closed (an unknown key is a
// compile error naming the member), every member is optional except where noted, and an omitted
// member keeps the C++ default of `ChartOptions`. Names follow ApexCharts: `tickAmount`,
// `dataLabels`, `strokeDashArray`. Strings that name a choice (`type`, `stackType`, `curve`,
// `position`, `shape`, `mode`, `align`) are checked by the converter, which reports a bad name as a
// `TESSERA_CHART_RECORD_VALUE` diagnostic. Colours are "#RGB", "#RRGGBB" or "#RRGGBBAA".
export type ChartPointRec = { x: float; y: float; z?: float };
// Map charts (docs/design/chart-map-family.md section 10): a series of a map holds `regions` (a value
// per region or place key) or `flows` (arcs and routes between place or region keys).
export type ChartMapDatumRec = { key: string; value: float };
export type ChartGeoPointRec = { lon: float; lat: float };
export type ChartMapFlowRec = {
  from: string;
  to: string;
  value?: float;
  name?: string;
  straight?: boolean;
  via?: ChartGeoPointRec[];
};
// Sankey diagrams (type "sankey", docs/reference/chart-options-typed.md section 5.6): a series holds
// `nodes` (an id, an optional label and colour) and `links` (a flow between two node ids).
export type ChartSankeyNodeRec = { id: string; label?: string; color?: string };
export type ChartSankeyLinkRec = { source: string; target: string; value: float };
export type ChartSeriesRec = {
  name: string;
  data?: float[];
  points?: ChartPointRec[];
  regions?: ChartMapDatumRec[];
  flows?: ChartMapFlowRec[];
  nodes?: ChartSankeyNodeRec[];
  links?: ChartSankeyLinkRec[];
};
export type ChartAxisRec = {
  show?: boolean;
  min?: float;
  max?: float;
  tickAmount?: int;
  categories?: string[];
  title?: string;
};
export type ChartBarRec = {
  horizontal?: boolean;
  stacked?: boolean;
  stackType?: string; // "normal" | "100"
  columnWidth?: float;
  groupGap?: float;
  borderRadius?: float;
};
export type ChartLegendRec = { show?: boolean; position?: string }; // top | bottom | left | right
export type ChartToggleRec = { enabled?: boolean };
export type ChartTooltipRec = { enabled?: boolean; shared?: boolean; followCursor?: boolean };
export type ChartGridRec = { show?: boolean; strokeDashArray?: float[]; rowStripes?: boolean };
export type ChartStrokeRec = { width?: float; curve?: string; dashArray?: float[] };
export type ChartMarkersRec = { size?: float; shape?: string };
export type ChartFillRec = { type?: string; opacity?: float }; // solid | gradient | pattern
export type ChartThemeRec = { mode?: string }; // light | dark
export type ChartAnimationsRec = {
  enabled?: boolean;
  speed?: float;
  delay?: float;
  gradually?: boolean;
  dynamic?: boolean;
};
export type ChartTitleRec = { text: string; align?: string }; // left | center | right
export type ChartMapRangeRec = { from: float; to: float; color: string; name?: string };
// `geo`: the options of the map types (type "choropleth", "bubbleMap", "arcs" or "routes").
export type ChartGeoRec = {
  geometry?: string; // geometry id in the pack
  label?: string; // breadcrumb text of the root
  projection?: string; // mercator | equirectangular | equalArea | albers | orthographic
  centerLon?: float;
  centerLat?: float;
  layout?: string; // boundary | hex | pixel
  tileLayout?: string;
  fuzzyJoin?: boolean;
  drilldown?: boolean;
  zoom?: boolean;
  maxZoom?: float;
  low?: string; // sequential scale colours
  high?: string;
  min?: float;
  max?: float;
  reverse?: boolean;
  noDataColor?: string;
  ranges?: ChartMapRangeRec[];
  maxRadius?: float; // bubbles
  minRadius?: float;
  cluster?: boolean; // bubbles: merge nearby places into counted bubbles
  clusterSize?: float; // cell width in logical pixels
  clusterShape?: string; // grid | hex
  clusterMin?: int; // fewer places than this stay single
  straight?: boolean; // arcs
  beads?: int;
  flowBeads?: boolean;
  flowPeriod?: float;
  flowLabel?: string;
  loading?: boolean;
  loadingText?: string;
  noDataText?: string;
  noData?: boolean; // draw the no-data state when nothing joins (default true)
};
// `sankey`: the options of type "sankey" (chart_sankey_record.hpp).
export type ChartSankeyRec = {
  align?: string; // left | right | center | justify
  nodeWidth?: float;
  nodePadding?: float;
  loops?: boolean; // keep a cycle's back edges as loop ribbons
  gradient?: boolean; // ribbon colour from the source to the target node
  linkOpacity?: float;
  showValues?: boolean; // the node value after its label
};
export type ChartOptionsRec = {
  xaxis?: ChartAxisRec;
  yaxis?: ChartAxisRec;
  bar?: ChartBarRec;
  legend?: ChartLegendRec;
  dataLabels?: ChartToggleRec;
  tooltip?: ChartTooltipRec;
  grid?: ChartGridRec;
  stroke?: ChartStrokeRec;
  markers?: ChartMarkersRec;
  fill?: ChartFillRec;
  theme?: ChartThemeRec;
  animations?: ChartAnimationsRec;
  title?: ChartTitleRec;
  subtitle?: ChartTitleRec;
  colors?: string[];
  geo?: ChartGeoRec;
  sankey?: ChartSankeyRec;
};

export type ChartProps = {
  label: string;
  id: string;
  type?: string; // bar | line | area | scatter | bubble | pie | donut | choropleth | bubbleMap | arcs | routes | sankey
  options?: ChartOptionsRec;
  series?: ChartSeriesRec[];
};

export function Chart({ label, id }: ChartProps) {
  return (
    <View role="group" aria-label={label} className="tchartx">
      <View id={id} role="img" aria-label={label} className="tchartx-surface"></View>
    </View>
  );
}

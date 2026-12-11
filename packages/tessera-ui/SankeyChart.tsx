// SPDX-License-Identifier: MIT

// `SankeyChart`, flows between nodes (docs/specs/components/SankeyChart.md): columns of nodes joined
// by ribbons whose width matches the flow value. Ribbons are cubic bands the box path cannot draw, so
// the component is the labeled frame plus ONE empty surface box (`id`) that a Sankey `ChartSurface`
// fills at run time, the same shape as `LineChart` without the axis. Developer C++ creates the surface
// with `ChartSurface::make_sankey` from a `SankeySpec` (nodes, links and options; build it in C++ or
// map the typed `<Chart type="sankey">` records with `sankey_spec_from_records`) and registers it with
// the app's `ChartSurfaceHost` through `attach_by_id(root, id, surface)`; `surface.sankey()->set_spec`
// swaps the data and tweens by node id. Until a surface is attached the box is empty.
//
// `id` must be unique in the scene and non-empty to be attachable. The surface box is 360 by 240 px;
// size the `SankeyChartConfig` to it. Parts: `tsankey`, `tsankey-surface` from `chart.css`.
//
// Accessibility: the chart is a `group` named by `label`; the surface box becomes an `img` named
// `label` whose value text (node and link counts, then every link with its value) and data table
// (source, target, value) the host sets from the surface. Node and link keyboard focus is not built.

export type SankeyChartProps = { label: string; id: string };

export function SankeyChart({ label, id }: SankeyChartProps) {
  return (
    <View role="group" aria-label={label} className="tsankey">
      <View id={id} role="img" aria-label={label} className="tsankey-surface"></View>
    </View>
  );
}

// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_chart_sankey` runtime test (issue #1614): it compiles the real
// `packages/tessera-ui/Chart.tsx` (TESSERA_CHART_TSX) and `SankeyChart.tsx` (TESSERA_SANKEY_TSX)
// with a page holding a `<SankeyChart>` frame and a `<Chart type="sankey">` that carries every
// Sankey record, and writes the generated headers. The runtime test builds the page under
// `TestApp`, maps the records with `sankey_spec_from_records` and attaches real Sankey surfaces, so
// the TSX types, the lowering, the codegen, the converter and the surface cannot drift apart
// unnoticed. See codegen_record_prop_pipeline.hpp for the arguments.

#include "codegen_record_prop_pipeline.hpp"

#ifndef TESSERA_CHART_TSX
#error "TESSERA_CHART_TSX must name packages/tessera-ui/Chart.tsx"
#endif
#ifndef TESSERA_SANKEY_TSX
#error "TESSERA_SANKEY_TSX must name packages/tessera-ui/SankeyChart.tsx"
#endif

namespace {

constexpr const char* kPage =
    "import { Chart } from \"./Chart\";\n"
    "import { SankeyChart } from \"./SankeyChart\";\n"
    "export function ChartSankeyPage() {\n"
    "  return (\n"
    "    <View className=\"page\">\n"
    "      <SankeyChart label=\"Energy flow\" id=\"energy\" />\n"
    "      <Chart label=\"Budget\" id=\"budget\" type=\"sankey\"\n"
    "        series={[{ name: \"Budget\",\n"
    "          nodes: [{ id: \"wages\", label: \"Wages\" }, { id: \"budget\", color: \"#facc15\" "
    "},\n"
    "                  { id: \"rent\", label: \"Rent\" }, { id: \"food\", color: \"bad\" }],\n"
    "          links: [{ source: \"wages\", target: \"budget\", value: 60 },\n"
    "                  { source: \"budget\", target: \"rent\", value: 35 },\n"
    "                  { source: \"budget\", target: \"food\", value: 25 }] }]}\n"
    "        options={{\n"
    "          sankey: { align: \"left\", nodeWidth: 12, nodePadding: 10, loops: true,\n"
    "                    gradient: false, linkOpacity: 0.6, showValues: true },\n"
    "          theme: { mode: \"dark\" },\n"
    "          tooltip: { enabled: false },\n"
    "          dataLabels: { enabled: false },\n"
    "          animations: { speed: 200 },\n"
    "          colors: [\"#3b82f6\", \"#ef4444\"]\n"
    "        }} />\n"
    "    </View>\n"
    "  );\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    using tessera::test::record_prop_emit::read_text;
    using tessera::test::record_prop_emit::SourceFile;
    return tessera::test::record_prop_emit::emit_project(
        {SourceFile{"ui/Chart.tsx", read_text(TESSERA_CHART_TSX)},
         SourceFile{"ui/SankeyChart.tsx", read_text(TESSERA_SANKEY_TSX)},
         SourceFile{"ui/ChartSankeyPage.tsx", kPage}},
        argc, argv);
}

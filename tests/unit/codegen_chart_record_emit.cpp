// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_chart_record` runtime test (ADR-102): it compiles the real
// `packages/tessera-ui/Chart.tsx` (its path is TESSERA_CHART_TSX) with a page that writes the
// first consumer's form, `<Chart type options series />`, for a bar chart with every option group
// and for a scatter chart, and writes the generated headers. The runtime test builds the page and
// maps what the generated aggregates hold to a `ChartSpec`, so the TSX types, the lowering, the
// codegen and `chart_spec_from_records` cannot drift apart unnoticed. See
// codegen_record_prop_pipeline.hpp for the arguments.

#include "codegen_record_prop_pipeline.hpp"

#ifndef TESSERA_CHART_TSX
#error "TESSERA_CHART_TSX must name packages/tessera-ui/Chart.tsx"
#endif

namespace {

constexpr const char* kPage =
    "import { Chart } from \"./Chart\";\n"
    "export function ChartRecordPage() {\n"
    "  return (\n"
    "    <View className=\"page\">\n"
    "      <Chart label=\"Sales\" id=\"sales\" type=\"bar\"\n"
    "        series={[{ name: \"Revenue\", data: [10, -5, 20] }, { name: \"Cost\", data: [4, 6, 8] "
    "}]}\n"
    "        options={{\n"
    "          xaxis: { categories: [\"Q1\", \"Q2\", \"Q3\"], title: \"Quarter\" },\n"
    "          yaxis: { min: -10, max: 20, tickAmount: 6 },\n"
    "          bar: { stacked: true, stackType: \"100\", columnWidth: 60, borderRadius: 4 },\n"
    "          legend: { show: true, position: \"top\" },\n"
    "          dataLabels: { enabled: false },\n"
    "          tooltip: { shared: true, followCursor: true },\n"
    "          grid: { strokeDashArray: [4, 2], rowStripes: true },\n"
    "          stroke: { width: 3, curve: \"smooth\", dashArray: [5] },\n"
    "          markers: { size: 4, shape: \"diamond\" },\n"
    "          fill: { type: \"gradient\", opacity: 0.8 },\n"
    "          theme: { mode: \"dark\" },\n"
    "          animations: { enabled: true, speed: 400, gradually: false },\n"
    "          title: { text: \"Sales\", align: \"center\" },\n"
    "          colors: [\"#3b82f6\", \"#ef444480\", \"#0f0\", \"nope\"]\n"
    "        }} />\n"
    "      <Chart label=\"Latency\" id=\"latency\" type=\"scatter\"\n"
    "        series={[{ name: \"p50\", points: [{ x: 1, y: 2 }, { x: 2, y: 3.5, z: 4 }] }]} />\n"
    "    </View>\n"
    "  );\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    using tessera::test::record_prop_emit::SourceFile;
    return tessera::test::record_prop_emit::emit_project(
        {SourceFile{"ui/Chart.tsx", tessera::test::record_prop_emit::read_text(TESSERA_CHART_TSX)},
         SourceFile{"ui/ChartRecordPage.tsx", kPage}},
        argc, argv);
}

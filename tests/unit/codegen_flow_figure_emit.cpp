// SPDX-License-Identifier: MIT
//
// Build-time tool of the compiled `<FlowFigure>` test (ADR-135). It compiles a tiny TSX sample
// through the real front end and writes the generated header (the compiled side) into the output
// directory. `codegen_flow_figure_runtime_tests` compiles that header and runs it. There is no
// evaluated side: a figure is data, so the expected builder calls are already pinned by
// tests/unit/codegen_flow_figure_tests.cpp.

#include "codegen_record_prop_pipeline.hpp"

namespace {

// One page with a figure: two nodes, one straight edge, one task with two steps and one cue. The
// ids, numeric values and order are fixed so the generated header is deterministic.
constexpr const char* kFlowDemoSource =
    "export function FlowDemo() {\n"
    "  return (\n"
    "    <View>\n"
    "      <FlowFigure width={320} height={200} duration={4} hold={0.5} className=\"fig\">\n"
    "        <FlowNode id=\"in\" x={10} y={20} width={60} height={30} label=\"In\" "
    "gradient=\"linear\" stops=\"0:#ff0000,1:#0000ff80\" />\n"
    "        <FlowNode id=\"out\" x={140} y={20} width={60} height={30} label=\"Out\" />\n"
    "        <FlowEdge from=\"in\" to=\"out\" route=\"smooth\" "
    "waypoints=\"40,35 75,10 110,35\" />\n"
    "        <FlowTask label=\"job\" start={0.25}>\n"
    "          <FlowStep at=\"in\" hold={0.2} />\n"
    "          <FlowStep at=\"out\" travel={0.4} />\n"
    "        </FlowTask>\n"
    "        <FlowCue target=\"out\" placement=\"below\" begin={1} end={2} text=\"Done\" />\n"
    "      </FlowFigure>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    using tessera::test::record_prop_emit::SourceFile;
    return tessera::test::record_prop_emit::emit_project(
        {SourceFile{"ui/FlowDemo.tsx", kFlowDemoSource}}, argc, argv);
}

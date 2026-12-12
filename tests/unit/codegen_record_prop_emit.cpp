// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_record_prop` runtime test (ADR-103): it compiles a TSX project
// that passes object literals and arrays of them to the record-typed props of a component that
// lives in another file, once constant and once reading the caller's state, and (issue #1701) a
// record-typed prop of a child instantiated from a list (`blocks.map(...)`). The runtime test
// compiles the generated headers and checks the values the child sees and how often it is woken, so
// an emitter that writes C++ the aggregate does not accept fails the build here instead of passing
// a string match. See codegen_record_prop_pipeline.hpp for the arguments.

#include "codegen_record_prop_pipeline.hpp"

namespace {

constexpr const char* kPlot =
    "export type Series = { name: string; data: float[]; hidden?: boolean };\n"
    "export type Axis = { min?: float; max?: float; title: string };\n"
    "export type Options = { axis: Axis; colors: string[]; ticks: int; log: boolean };\n"
    "export type PlotProps = { label: string; options?: Options; series: Series[] };\n"
    "export function Plot({ label, options, series }: PlotProps) {\n"
    "  return <View aria-label={label} className=\"plot\"/>;\n"
    "}\n";

constexpr const char* kBlockRow = "export type Block = { id: string; active: boolean };\n"
                                  "export type BlockRowProps = { block: Block };\n"
                                  "export function BlockRow({ block }: BlockRowProps) {\n"
                                  "  return <View aria-label={block.id}/>;\n"
                                  "}\n";

// `fixed` is constant; `live` reads the caller's state and prop, so it is rewritten (and compared)
// when that cell changes. The mapped `BlockRow` is issue #1701: a record-typed prop of a child
// instantiated from a list, whose per-item refresh noted the aggregate prop bit the child's base
// never declares (it declares one bit per leaf member).
constexpr const char* kDash =
    "import { Plot } from \"./Plot\";\n"
    "import { BlockRow } from \"./BlockRow\";\n"
    "import type { Block } from \"./BlockRow\";\n"
    "type DashProps = { top: int };\n"
    "export function Dash({ top }: DashProps) {\n"
    "  const [log, setLog] = useState<bool>(false);\n"
    "  const [blocks, setBlocks] = useState<Block[]>([{ id: \"a\", active: true }]);\n"
    "  return (\n"
    "    <View className=\"dash\">\n"
    "      <Plot label=\"fixed\"\n"
    "        options={{ ticks: 5, log: false, colors: [\"#fff\", \"#000\"],\n"
    "          axis: { title: \"Q\", max: 20.5 } }}\n"
    "        series={[{ name: \"A\", data: [10, -5, 20.5] }, { name: \"B\", data: [], hidden: true "
    "}]} />\n"
    "      <Plot label=\"live\"\n"
    "        options={{ ticks: top, log: log, colors: [], axis: { title: \"live\", min: -1 } }}\n"
    "        series={[{ name: \"S\", data: [1, 2] }]} />\n"
    "      {blocks.map((b, i) => (\n"
    "        <BlockRow key={i} block={b}/>\n"
    "      ))}\n"
    "    </View>\n"
    "  );\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    using tessera::test::record_prop_emit::SourceFile;
    return tessera::test::record_prop_emit::emit_project({SourceFile{"ui/Plot.tsx", kPlot},
                                                          SourceFile{"ui/BlockRow.tsx", kBlockRow},
                                                          SourceFile{"ui/Dash.tsx", kDash}},
                                                         argc, argv);
}

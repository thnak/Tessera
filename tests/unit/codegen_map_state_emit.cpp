// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_map_state` runtime test (ADR-111 item 4): it compiles a TSX
// component that holds `Record<string, int>` and `Map<string, string>` state (ADR-111 item 4)
// through the real front end and writes `Board.g.hpp` into argv[1]. The runtime test compiles that
// header and clicks it.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

constexpr const char* kSource =
    "import { useState } from \"tessera\";\n"
    "export function Board() {\n"
    "  const [scores, setScores] = useState<Record<string, int>>({ \"a\": 1 });\n"
    "  const [names, setNames] = useState<Map<string, string>>(new Map());\n"
    "  const [key, setKey] = useState<string>(\"x\");\n"
    "  return (\n"
    "    <View>\n"
    "      <View onClick={() => setScores({ ...scores, [key]: 5 })} />\n"
    "      <View onClick={() => setScores({ ...scores, [key]: scores[key] + 1 })} />\n"
    "      <View onClick={() => setNames(new Map(names).set(\"k\", \"v\"))} />\n"
    "      <View onClick={() => setScores({})} />\n"
    "      <View onClick={() => { if (names.has(\"k\")) { setKey(names.get(\"k\")); } }} />\n"
    "      <View onClick={() => setNames(new Map(names).delete(\"k\"))} />\n"
    "      <View onClick={() => setKey(Object.keys(scores).length > 1 ? \"many\" : \"one\")} />\n"
    "    </View>\n"
    "  );\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: codegen_map_state_emit <out-dir>\n";
        return 2;
    }
    const std::string text = kSource;
    const jsx::ModuleParseResult parsed = jsx::parse_module(text);
    const jsx::SourceMap map(text);
    if (!parsed.ok()) {
        std::cerr << "the fixture does not parse";
        for (const auto& diagnostic : parsed.diagnostics) {
            std::cerr << ": " << diagnostic.code << ": " << diagnostic.message;
        }
        std::cerr << "\n";
        return 1;
    }
    const rules::AnalyzedModule analyzed = rules::analyze_module(*parsed.root, map);
    if (analyzed.has_errors()) {
        std::cerr << "analysis: " << analyzed.diagnostics.front().code << ": "
                  << analyzed.diagnostics.front().message << "\n";
        return 1;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Board.tsx", parsed.root.get(), &analyzed, &map}};
    lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "demo");
    if (!lowered) {
        std::cerr << "lowering: " << lowered.error().front().code << ": "
                  << lowered.error().front().message << "\n";
        return 1;
    }
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.stylesheets = std::move(lowered->stylesheets);
    module.types = std::move(lowered->types);
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    if (!generated) {
        std::cerr << "codegen: " << generated.error().front() << "\n";
        return 1;
    }
    for (const codegen::GeneratedFile& file : *generated) {
        std::ofstream out(std::filesystem::path(argv[1]) / file.path, std::ios::binary);
        out << file.text;
    }
    return 0;
}

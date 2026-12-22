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
#include "tessera/detail/write_if_changed.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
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
    "      <View onClick={() => { for (const k of Object.keys(scores)) { if (k === \"a\") { "
    "setKey(\"loop-hit\"); } } }} />\n"
    "      <View onClick={() => { let sum = 0; for (const value of Object.values(scores)) { "
    "sum += value; } setKey(sum === 1 ? \"values-ok\" : \"bad\"); }} />\n"
    "      <View onClick={() => { for (const k of scores) { if (k === \"a\") { "
    "setKey(\"direct-ok\"); } } }} />\n"
    "      <View onClick={() => { for (const [k, v] of Object.entries(scores)) { "
    "setKey(v === 1 ? k : \"bad\"); } }} />\n"
    "      <View onClick={() => { let sum = 0; for (const v of Object.values(scores)) { "
    "sum += v; } setKey(sum + scores.size === 2 ? \"sum-size-ok\" : \"bad\"); }} />\n"
    "      <View onClick={() => setKey(Object.entries(scores).map(([k, v], i) => v + i)"
    ".reduce((t, x) => t + x, 0) === 1 ? \"map-ok\" : \"bad\")} />\n"
    "      {Object.entries(scores).map(([name, score]) => (\n"
    "        <Text key={name}>{`${name}=${score}`}</Text>\n"
    "      ))}\n"
    "    </View>\n"
    "  );\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_map_state_emit <out-dir>\n";
        return 2;
    }
    const std::string text = kSource;
    const jsx::ModuleParseResult parsed = jsx::parse_module(text);
    const jsx::SourceMap map(text);
    if (!parsed.ok()) {
        tessera::testing::err() << "the fixture does not parse";
        for (const auto& diagnostic : parsed.diagnostics) {
            tessera::testing::err() << ": " << diagnostic.code << ": " << diagnostic.message;
        }
        tessera::testing::err() << "\n";
        return 1;
    }
    const rules::AnalyzedModule analyzed = rules::analyze_module(*parsed.root, map);
    if (analyzed.has_errors()) {
        tessera::testing::err() << "analysis: " << analyzed.diagnostics.front().code << ": "
                                << analyzed.diagnostics.front().message << "\n";
        return 1;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Board.tsx", parsed.root.get(), &analyzed, &map}};
    lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "demo");
    if (!lowered) {
        tessera::testing::err() << "lowering: " << lowered.error().front().code << ": "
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
        tessera::testing::err() << "codegen: " << generated.error().front() << "\n";
        return 1;
    }
    for (const codegen::GeneratedFile& file : *generated) {
        tessera::detail::write_if_changed(std::filesystem::path(argv[1]) / file.path, file.text);
    }
    return 0;
}

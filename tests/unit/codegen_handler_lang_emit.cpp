// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_handler_lang` runtime test (ADR-111): it compiles a TSX component
// that uses a `for...of` handler loop, array spread and `Set` state through the real front end and
// writes `Picker.g.hpp` into argv[1]. The runtime test compiles that header and clicks it.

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
    "export function Picker() {\n"
    "  const [items, setItems] = useState<string[]>([\"a\", \"b\", \"c\"]);\n"
    "  const [chosen, setChosen] = useState<Set<string>>(new Set());\n"
    "  const [seeded, setSeeded] = useState<Set<string>>(new Set(items));\n"
    "  const [more, setMore] = useState<Set<string>>(new Set([...items, \"a\", \"z\"]));\n"
    "  const [count, setCount] = useState<int>(0);\n"
    "  return (\n"
    "    <View aria-label={seeded.has(\"a\") && more.has(\"z\") ? \"ok\" : \"no\"}>\n"
    "      <View onClick={() => { for (const it of items) { if (it !== \"b\") { setCount((c) => "
    "c + 1); } } }} />\n"
    "      <View onClick={() => setChosen(new Set([...chosen, \"b\", \"a\", \"b\"]))} />\n"
    "      <View onClick={() => setItems([\"z\", ...items, \"y\"])} />\n"
    "      <View onClick={() => { for (const it of items.filter((x) => chosen.has(x))) { "
    "setCount((c) => c + 10); } }} />\n"
    "      <View onClick={() => setChosen(new Set())} />\n"
    "      <View onClick={() => { for (const it of [...items, \"d\"]) { setCount((c) => c + 100); "
    "} "
    "}} />\n"
    "      <View onClick={() => { let sum = 0; for (const it of items) { if (it !== \"b\") { "
    "sum += 1; } } setCount(sum); }} />\n"
    "      <Text>{chosen.has(\"b\") ? \"yes\" : \"no\"}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_handler_lang_emit <out-dir>\n";
        return 2;
    }
    const std::string text = kSource;
    const jsx::ModuleParseResult parsed = jsx::parse_module(text);
    const jsx::SourceMap map(text);
    if (!parsed.ok()) {
        tessera::testing::err() << "the fixture does not parse\n";
        return 1;
    }
    const rules::AnalyzedModule analyzed = rules::analyze_module(*parsed.root, map);
    if (analyzed.has_errors()) {
        tessera::testing::err() << "analysis: " << analyzed.diagnostics.front().code << ": "
                                << analyzed.diagnostics.front().message << "\n";
        return 1;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Picker.tsx", parsed.root.get(), &analyzed, &map}};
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

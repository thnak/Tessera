// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_custom_element_dynamic` runtime test (issue #1432): it compiles a
// TSX page with a conditional-branch `<CustomElement>` and a keyed-list `<CustomElement>` (prop
// expressions reading the loop item and index), lowers against the manifest spec and writes the
// generated base into argv[1].

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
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
    "import { CustomElement, useState } from \"tessera\";\n"
    "export function DynamicPage() {\n"
    "  const [count, setCount] = useState<int>(0);\n"
    "  const [visible, setVisible] = useState<bool>(true);\n"
    "  const [rows, setRows] = useState<string[]>([\"a\", \"b\"]);\n"
    "  const [selected, setSelected] = useState<int>(0);\n"
    "  const [part, setPart] = useState<int>(0);\n"
    "  return (\n"
    "    <View className=\"page\" windowing=\"off\" aria-label={`sel ${selected} part ${part}`}\n"
    "      style={{ width: 300, height: 200 }}>\n"
    "      {visible && (\n"
    "        <CustomElement element=\"Gauge\" className=\"cond-gauge\"\n"
    "          props={{ value: count, label: \"Cond\", tint: \"#4cc9f0\", origin: [1, 2] }}\n"
    "          onSelect={(e) => setCount(e.id)}\n"
    "          onPointer={(e) => setPart(e.partId)} />\n"
    "      )}\n"
    "      {rows.map((row, i) => (\n"
    "        <View className=\"row\" key={row}>\n"
    "          <CustomElement element=\"Gauge\" className=\"row-gauge\"\n"
    "            props={{ value: count, label: row, tint: \"#4cc9f0\", origin: [i, 2] }}\n"
    "            onSelect={(e) => setSelected(e.id + i)}\n"
    "            onPointer={(e) => setPart(e.partId + i)} />\n"
    "          {visible && (\n"
    "            <CustomElement element=\"Gauge\" className=\"row-extra\"\n"
    "              props={{ value: count, label: \"Extra\", tint: \"#4cc9f0\", origin: [i, 3] }} "
    "/>\n"
    "          )}\n"
    "        </View>\n"
    "      ))}\n"
    "    </View>\n"
    "  );\n"
    "}\n";

lowering::CustomElementSpec gauge_spec() {
    lowering::CustomElementSpec spec;
    spec.id = "Gauge";
    spec.props = {{"value", "float", true},
                  {"label", "string", false},
                  {"tint", "color", false},
                  {"origin", "vec2", false}};
    lowering::CustomElementEventSpec select;
    select.name = "select";
    select.payload = {{"id", "int"}};
    spec.events = {select};
    spec.input = {"pointer"};
    return spec;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_custom_element_dynamic_emit <out-dir>\n";
        return 2;
    }
    const std::string text = kSource;
    const jsx::ModuleParseResult parsed = jsx::parse_module(text);
    const jsx::SourceMap map(text);
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    if (!parsed.ok()) {
        tessera::testing::err() << "the fixture does not parse\n";
        return 1;
    }
    const jsx::ExpansionMetrics metrics =
        jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
    for (const jsx::Diagnostic& diagnostic : sink.diagnostics()) {
        if (diagnostic.severity == jsx::Severity::Error) {
            tessera::testing::err()
                << "expansion: " << diagnostic.code << ": " << diagnostic.message << "\n";
            return 1;
        }
    }
    const rules::AnalyzedModule analyzed =
        rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr, &metrics.call_sites);
    if (analyzed.has_errors()) {
        tessera::testing::err() << "analysis: " << analyzed.diagnostics.front().code << ": "
                                << analyzed.diagnostics.front().message << "\n";
        return 1;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/DynamicPage.tsx", parsed.root.get(), &analyzed, &map}};
    const std::vector<lowering::CustomElementSpec> specs{gauge_spec()};
    lowering::ModuleLoweringResult lowered =
        lowering::lower_project(sources, "demo", {}, {}, specs);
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
    module.stores = std::move(lowered->stores);
    codegen::CodegenOptions options;
    codegen::CustomElementSchema schema;
    schema.id = "Gauge";
    schema.props = {{"value", "float"}, {"label", "string"}, {"tint", "color"}, {"origin", "vec2"}};
    codegen::CustomElementEventSchema select;
    select.name = "select";
    select.payload = {{"id", "int"}};
    schema.events = {select};
    schema.input = {"pointer"};
    options.custom_elements = {schema};
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt, options);
    if (!generated) {
        tessera::testing::err() << "codegen: " << generated.error().front() << "\n";
        return 1;
    }
    for (const codegen::GeneratedFile& file : *generated) {
        tessera::detail::write_if_changed(std::filesystem::path(argv[1]) / file.path, file.text);
    }
    return 0;
}

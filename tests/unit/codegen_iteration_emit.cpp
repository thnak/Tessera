// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_iteration` runtime test (issue #1533): it compiles a TSX
// component with a handler `switch`, `forEach`, destructuring, map and set iteration and a looping
// block `useMemo` through the real front end and writes `Deck.g.hpp` into argv[1].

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
    "import { useMemo, useState } from \"react\";\n"
    "type Row = { id: string; qty: int };\n"
    "export function Deck() {\n"
    "  const [items, setItems] = useState<string[]>([\"a\", \"b\", \"c\"]);\n"
    "  const [m, setM] = useState<Map<string, int>>(new Map());\n"
    "  const [rows, setRows] = useState<Row[]>([{ id: \"r\", qty: 2 }, { id: \"s\", qty: 3 }]);\n"
    "  const [picked, setPicked] = useState<Set<string>>(new Set([\"q\", \"q\", \"z\"]));\n"
    "  const [mode, setMode] = useState<string>(\"a\");\n"
    "  const [log, setLog] = useState<string>(\"\");\n"
    "  const [n, setN] = useState<int>(0);\n"
    "  const total = useMemo(() => { let t = 0; for (const r of rows) { t += r.qty; } "
    "return t + 1; }, [rows]);\n"
    "  return (\n"
    "    <View>\n"
    "      <View onClick={() => { switch (mode) { case \"a\": setMode(\"b\"); break; "
    "case \"b\": case \"c\": { setMode(\"d\"); break; } default: setMode(\"a\"); } }} />\n"
    "      <View onClick={() => items.forEach((x) => { if (x === \"b\") return; "
    "setLog(`${log}${x}`); })} />\n"
    "      <View onClick={() => setM(new Map(m).set(\"k\", 4))} />\n"
    "      <View onClick={() => setM(new Map(m).set(\"j\", 5))} />\n"
    "      <View onClick={() => { m.forEach((v) => setN(n + v)); }} />\n"
    "      <View onClick={() => setN(Array.from(m.values()).length + [...m.keys()].length * 10 "
    "+ Array.from(picked).length * 100 + picked.values().length * 1000)} />\n"
    "      <View onClick={() => { for (const [k, v] of m) { setLog(`${log}${k}`); } "
    "for (const [k, v] of m.entries()) { setN(n + v); } }} />\n"
    "      <View onClick={() => { for (const { id, qty } of rows) { "
    "setLog(`${log}${id}`); setN(n + qty); } }} />\n"
    "      <View onClick={() => { for (const row of rows) { const { id: key } = row; "
    "switch (key) { case \"r\": continue; default: setLog(`${log}${key}`); } } }} />\n"
    "      <View onClick={() => setN(Object.entries(m).filter(([k, v]) => v > 4).length + "
    "total * 10)} />\n"
    "      {Object.entries(m).filter(([k, v]) => v > 4).map(([k, v]) => (\n"
    "        <Text key={k}>{`${k}=${v}`}</Text>\n"
    "      ))}\n"
    "    </View>\n"
    "  );\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_iteration_emit <out-dir>\n";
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
        lowering::ModuleSource{"ui/Deck.tsx", parsed.root.get(), &analyzed, &map}};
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

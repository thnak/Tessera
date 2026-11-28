// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_store_tsx` runtime test (issue #1102): it compiles a TSX file
// that declares a zustand-shim store and a component that reads and drives it, via the real front
// end (parse, shim pass, analyse, lower, generate), and writes `Badge.g.hpp`, `CartStore.store.hpp`
// and `demo_types.hpp` into the directory given as argv[1]. The runtime test compiles them against
// a real `UpdateScheduler` and drives the generated `tessera::store::CartStore`. Exit 1 with the
// first diagnostic on any front-end failure.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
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

constexpr const char* kSource = "import { create } from \"zustand\";\n"
                                "type Cart = { count: int; label: string };\n"
                                "const useCart = create<Cart>()((set, get) => ({\n"
                                "  count: 0,\n"
                                "  label: \"cart\",\n"
                                "  add: (n: int) => set((s) => ({ count: s.count + n })),\n"
                                "  rename: (name: string) => set({ label: name }),\n"
                                "  twice: () => set({ count: get().count * 2 }),\n"
                                "  reset: () => set({ count: 0, label: \"cart\" }),\n"
                                "}));\n"
                                "export function Badge() {\n"
                                "  const count = useCart((s) => s.count);\n"
                                "  const label = useCart((s) => s.label);\n"
                                "  const add = useCart((s) => s.add);\n"
                                "  return <View onClick={() => add(3)}>\n"
                                "    <Text>{label}</Text>\n"
                                "    <Text>{`${count}`}</Text>\n"
                                "  </View>;\n"
                                "}\n";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: codegen_store_tsx_emit <out-dir>\n";
        return 2;
    }

    const std::string text = kSource;
    const jsx::ModuleParseResult parsed = jsx::parse_module(text);
    const jsx::SourceMap map(text);
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    if (!parsed.ok()) {
        std::cerr << "the fixture does not parse\n";
        return 1;
    }
    const jsx::ExpansionMetrics metrics =
        jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
    for (const jsx::Diagnostic& diagnostic : sink.diagnostics()) {
        if (diagnostic.severity == jsx::Severity::Error) {
            std::cerr << "shim: " << diagnostic.code << ": " << diagnostic.message << "\n";
            return 1;
        }
    }
    const rules::AnalyzedModule analyzed =
        rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr, &metrics.call_sites);
    if (analyzed.has_errors()) {
        std::cerr << "analysis: " << analyzed.diagnostics.front().code << ": "
                  << analyzed.diagnostics.front().message << "\n";
        return 1;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Badge.tsx", parsed.root.get(), &analyzed, &map}};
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
    module.stores = std::move(lowered->stores);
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

// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_inline_effect_tsx` runtime test (#1235): compiles a TSX component
// whose `useEffect` has a service-call body, a timer setter and a returned inline cleanup (no
// `bind::` region) through the real front end, and writes `Tracker.g.hpp` into argv[1]. The
// runtime test then compiles that header and drives it with a `ManualClock`/`TimerQueue` and a
// `Recorder` service to observe the mount, dependency-change and unmount cleanup order.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/compiler/services/manifest_types.hpp"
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
namespace services = tessera::compiler::services;

constexpr const char* kSource = "import { useState, useEffect, useService } from \"tessera\";\n"
                                "export function Tracker() {\n"
                                "  const rec = useService<Recorder>();\n"
                                "  const [label, setLabel] = useState<string>(\"a\");\n"
                                "  useEffect(() => {\n"
                                "    rec.enter(label);\n"
                                "    setTimeout(() => setLabel(\"b\"), 100);\n"
                                "    return () => { rec.leave(\"cleanup\"); };\n"
                                "  }, [label]);\n"
                                "  return <View><Text>{label}</Text></View>;\n"
                                "}\n";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_inline_effect_tsx_emit <out-dir>\n";
        return 2;
    }
    services::ManifestService rec;
    rec.id = "demo.recorder";
    rec.name = "Recorder";
    rec.cpp_type = "demo::Recorder";
    rec.header = "demo/recorder.hpp";
    rec.methods.push_back({"enter", {{"label", "string"}}, "void"});
    rec.methods.push_back({"leave", {{"label", "string"}}, "void"});
    services::ServicesManifest manifest;
    manifest.services.push_back(std::move(rec));

    const std::string text = kSource;
    const jsx::ModuleParseResult parsed = jsx::parse_module(text);
    const jsx::SourceMap map(text);
    if (!parsed.ok()) {
        tessera::testing::err() << "the fixture does not parse\n";
        return 1;
    }
    const rules::AnalyzedModule analyzed =
        rules::analyze_module(*parsed.root, map, {}, nullptr, nullptr, &manifest);
    if (analyzed.has_errors()) {
        tessera::testing::err() << "analysis: " << analyzed.diagnostics.front().code << ": "
                                << analyzed.diagnostics.front().message << "\n";
        return 1;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Tracker.tsx", parsed.root.get(), &analyzed, &map}};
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

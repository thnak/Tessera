// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_mutation_tsx` test (ADR-115, issue #1525): compiles a TSX
// component that calls `useMutation` through the real front end (analysis against a services
// manifest, lowering, the ADR-040 generator) and writes `EditForm.g.hpp` into the directory given
// as argv[1]. Exit 1 with the first diagnostic on any failure.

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

constexpr const char* kSource =
    "import { useState, useService, useResource, useMutation } from \"tessera\";\n"
    "export function EditForm() {\n"
    "  const api = useService<Api>();\n"
    "  const [name, setName] = useState<string>(\"bob\");\n"
    "  const [saved, setSaved] = useState<int>(0);\n"
    "  const count = useResource(api.loadCount, { name });\n"
    "  const save = useMutation(api.saveItem, {\n"
    "    onSuccess: () => setSaved(saved + 1),\n"
    "    onError: () => setSaved(99),\n"
    "    invalidates: [count],\n"
    "  });\n"
    "  return (\n"
    "    <View onClick={() => save.mutate(name, 3)}>\n"
    "      <Text>{save.isPending ? \"saving\" : \"idle\"}</Text>\n"
    "      <Text>{save.error}</Text>\n"
    "      <Text>{save.isError ? \"failed\" : \"ok\"}</Text>\n"
    "      <Text>{saved}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_mutation_tsx_emit <out-dir>\n";
        return 2;
    }
    services::ManifestService api;
    api.id = "demo.mutation-api";
    api.name = "Api";
    api.cpp_type = "demo::MutationApi";
    api.header = "demo/mutation_api.hpp";
    api.methods.push_back({"loadCount", {{"name", "string"}}, "int"});
    api.methods.push_back({"saveItem", {{"name", "string"}, {"qty", "int"}}, "void"});
    services::ServicesManifest manifest;
    manifest.services.push_back(std::move(api));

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
        lowering::ModuleSource{"ui/EditForm.tsx", parsed.root.get(), &analyzed, &map}};
    lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "mutdemo");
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

// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_resource_data_tsx` test (#1525, ADR-108): compiles a TSX
// component that reads a list-of-records and a record `useResource` through the real front end
// (analysis against a services manifest, lowering, the ADR-040 generator) and writes `Inbox.g.hpp`
// and `resdata_types.hpp` into the directory given as argv[1]. Exit 1 with the first diagnostic on
// any failure.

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
    "import { useState, useService, useResource, useEffect } from \"tessera\";\n"
    "type Item = { id: int; title: string };\n"
    "export function Inbox() {\n"
    "  const api = useService<Navigator>();\n"
    "  const [folder, setFolder] = useState<string>(\"inbox\");\n"
    "  const mail = useResource(api.loadItems, { folder });\n"
    "  const top = useResource(api.loadItem, { folder });\n"
    "  const maybe = useResource(api.loadMaybe, { folder });\n"
    "  // Note: bind::track\n"
    "  useEffect(() => { remember(mail.data); }, [mail.data]);\n"
    "  return <View>\n"
    "    <Text>{mail.status}</Text><Text>{`${mail.data.length} items`}</Text>\n"
    "    <Text>{top.data.title}</Text>\n"
    "    <View>{mail.data.map((item) => <Text key={item.title}>{item.title}</Text>)}</View>\n"
    "    <Text>{maybe.data?.title ?? \"nothing\"}</Text>\n"
    "  </View>;\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_resource_data_tsx_emit <out-dir>\n";
        return 2;
    }
    services::ManifestService nav;
    nav.id = "demo.nav";
    nav.name = "Navigator";
    nav.cpp_type = "demo::Navigator";
    nav.header = "demo/services.hpp";
    nav.methods.push_back({"loadItems", {{"folder", "string"}}, "list<Item>"});
    nav.methods.push_back({"loadItem", {{"folder", "string"}}, "Item"});
    nav.methods.push_back({"loadMaybe", {{"folder", "string"}}, "optional<Item>"});
    services::ServicesManifest manifest;
    manifest.services.push_back(std::move(nav));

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
        lowering::ModuleSource{"ui/Inbox.tsx", parsed.root.get(), &analyzed, &map}};
    lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "resdata");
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

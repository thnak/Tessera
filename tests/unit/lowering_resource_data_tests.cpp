// SPDX-License-Identifier: MIT

// Issue #1525 (ADR-108 slice 1): `useResource` whose method returns a list of records, a record or
// an optional record. The lowering keeps the declared type as `Resource.type`, the validator
// member-checks `res::x.data.field`, and a record the module does not declare leaves `.data`
// untyped.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/ir_json.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/compiler/services/manifest_types.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace lowering_module_test;
namespace services = tessera::compiler::services;

services::ServicesManifest make_manifest() {
    services::ManifestService api;
    api.id = "demo.api";
    api.name = "Api";
    api.cpp_type = "demo::Api";
    api.header = "demo/api.hpp";
    api.methods.push_back({"loadFeed", {{"query", "string"}}, "string"});
    api.methods.push_back({"loadItems", {{"query", "string"}}, "list<Item>"});
    api.methods.push_back({"loadItem", {{"query", "string"}}, "Item"});
    api.methods.push_back({"loadMaybe", {{"query", "string"}}, "optional<Item>"});
    api.methods.push_back({"loadGhosts", {{"query", "string"}}, "list<Ghost>"});
    services::ServicesManifest manifest;
    manifest.services.push_back(std::move(api));
    return manifest;
}

struct ServiceFile {
    ServiceFile(std::string path, std::string text, const services::ServicesManifest* manifest)
        : file(std::move(path)),
          source(std::move(text)),
          parsed(jsx::parse_module(source)),
          map(source),
          analyzed(rules::analyze_module(*parsed.root, map, {}, nullptr, nullptr, manifest)) {}
    ServiceFile(const ServiceFile&) = delete;
    ServiceFile& operator=(const ServiceFile&) = delete;

    [[nodiscard]] lowering::ModuleSource module_source() const {
        return lowering::ModuleSource{file, parsed.root.get(), &analyzed, &map};
    }
    [[nodiscard]] std::string first_code() const {
        return analyzed.diagnostics.empty() ? std::string()
                                            : std::string(analyzed.diagnostics.front().code);
    }

    std::string file;
    std::string source;
    jsx::ModuleParseResult parsed;
    jsx::SourceMap map;
    rules::AnalyzedModule analyzed;
};

constexpr std::string_view kImports =
    "import { useState, useService, useResource, useTransition, useDeferredValue, useEffect, "
    "Suspense } from \"tessera\";\n";

constexpr std::string_view kApi = "  const api = useService<Api>();\n"
                                  "  const [query, setQuery] = useState<string>(\"\");\n";

struct Lowered {
    std::unique_ptr<ServiceFile> file;
    std::optional<ir::IrModule> module;
    std::string codes; // validator codes, ';'-joined
    std::vector<ir::IrDiagnostic> diagnostics;
    std::string error;
};

Lowered lower(std::string text, const services::ServicesManifest& manifest) {
    Lowered out;
    out.file = std::make_unique<ServiceFile>("ui/Feed.tsx", std::move(text), &manifest);
    if (out.file->analyzed.has_errors()) {
        out.error = "analysis: " + out.file->first_code();
        return out;
    }
    const std::vector<lowering::ModuleSource> sources{out.file->module_source()};
    lowering::ModuleLoweringResult result = lowering::lower_project(sources, "feed");
    if (!result) {
        out.error = "lowering: " + std::string(result.error().front().code) + ": " +
                    result.error().front().message;
        return out;
    }
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    module.stylesheets = std::move(result->stylesheets);
    module.types = std::move(result->types);
    check(tessera::compiler::ids::assign_identity(module, "feed").has_value(), "identity");
    out.diagnostics = ir::validate(module);
    for (const auto& diagnostic : out.diagnostics) {
        out.codes += diagnostic.code + ";";
    }
    out.module = std::move(module);
    return out;
}

// ADR-108 slice 1, issue #1525: `.data` of a list, a record and an optional of a declared record.
std::string with_item(std::string_view body, std::string_view root) {
    return std::string(kImports) + "type Item = { id: int; title: string };\n" +
           "export function Feed() {\n" + std::string(body) + "  return " + std::string(root) +
           ";\n}\n";
}

void test_structured_data_types() {
    const services::ServicesManifest manifest = make_manifest();
    const Lowered lowered = lower(
        with_item(std::string(kApi) + "  const list = useResource(api.loadItems, { query });\n"
                                      "  const one = useResource(api.loadItem, { query });\n"
                                      "  const maybe = useResource(api.loadMaybe, { query });\n",
                  "<View><Text>{`${list.data.length}`}</Text><Text>{one.data.title}</Text></View>"),
        manifest);
    check(lowered.module.has_value(), "a structured resource lowers: " + lowered.error);
    if (!lowered.module) {
        return;
    }
    check_eq(lowered.codes, "", "the module validates (the record counts as used)");
    const auto& resources = lowered.module->components.at(0).resources;
    check(resources.size() == 3, "three resources");
    if (resources.size() != 3) {
        return;
    }
    check_eq(resources[0].type, "list<Item>", "a list of records types data as list<Item>");
    check_eq(resources[1].type, "Item", "a record types data as the record");
    check_eq(resources[2].type, "optional<Item>", "an optional record keeps optional<>");
    const std::string json = ir::write_ir_json(*lowered.module);
    check(json.find("res::one.data.title") != std::string::npos,
          "a field of a record-typed .data is a dotted res:: reference");
}

void test_structured_data_diagnostics() {
    const services::ServicesManifest manifest = make_manifest();
    const Lowered bad_field =
        lower(with_item(std::string(kApi) + "  const one = useResource(api.loadItem, { query });\n",
                        "<Text>{one.data.nope}</Text>"),
              manifest);
    check(bad_field.codes.find("TESSERA_IR_UNRESOLVED") != std::string::npos ||
              bad_field.error.find("nope") != std::string::npos,
          "a field the record does not have is reported: " + bad_field.codes + bad_field.error);
    // A record the module does not declare leaves `.data` untyped, as before this slice.
    const Lowered ghost =
        lower(with_item(std::string(kApi) + "  const g = useResource(api.loadGhosts, { query });\n",
                        "<Text>{g.status}</Text>"),
              manifest);
    check(ghost.module.has_value(), "an undeclared record still lowers: " + ghost.error);
    if (ghost.module) {
        check_eq(ghost.module->components.at(0).resources.at(0).type, "",
                 "an undeclared record leaves data untyped");
    }
}

} // namespace

int main() {
    test_structured_data_types();
    test_structured_data_diagnostics();
    if (failures == 0) {
        tessera::testing::out() << "lowering resource data tests passed\n";
    }
    return failures == 0 ? 0 : 1;
}

// SPDX-License-Identifier: MIT

// Issue #1525 (ADR-115): `useMutation`. The analyzer accepts `useMutation(api.method, { onSuccess,
// onError, invalidates })`, the lowering produces one `mutations[]` entry plus the pending, failed
// and error state cells its reads resolve to, `save.mutate(...)` is a `mutate` action, and the
// forms outside V1 are diagnostics that name the supported shape.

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
    api.methods.push_back({"loadCount", {{"name", "string"}}, "int"});
    api.methods.push_back({"saveItem", {{"name", "string"}, {"qty", "int"}}, "void"});
    api.methods.push_back({"ping", {}, "void"});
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
    "import { useState, useService, useResource, useMutation } from \"tessera\";\n";

std::string component(std::string_view body, std::string_view root) {
    return std::string(kImports) + "export function Form() {\n" +
           "  const api = useService<Api>();\n"
           "  const [name, setName] = useState<string>(\"a\");\n"
           "  const [open, setOpen] = useState<bool>(true);\n"
           "  const count = useResource(api.loadCount, { name });\n" +
           std::string(body) + "  return " + std::string(root) + ";\n}\n";
}

struct Lowered {
    std::unique_ptr<ServiceFile> file;
    std::optional<ir::IrModule> module;
    std::string codes; // validator codes, ';'-joined
    std::string error;
};

Lowered lower(std::string text, const services::ServicesManifest& manifest) {
    Lowered out;
    out.file = std::make_unique<ServiceFile>("ui/Form.tsx", std::move(text), &manifest);
    if (out.file->analyzed.has_errors()) {
        out.error = "analysis: " + out.file->first_code();
        return out;
    }
    const std::vector<lowering::ModuleSource> sources{out.file->module_source()};
    lowering::ModuleLoweringResult result = lowering::lower_project(sources, "form");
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
    check(tessera::compiler::ids::assign_identity(module, "form").has_value(), "identity");
    for (const auto& diagnostic : ir::validate(module)) {
        out.codes += diagnostic.code + ";";
    }
    out.module = std::move(module);
    return out;
}

constexpr std::string_view kSave = "  const save = useMutation(api.saveItem, {\n"
                                   "    onSuccess: () => setOpen(false),\n"
                                   "    onError: () => setName(\"\"),\n"
                                   "    invalidates: [count],\n"
                                   "  });\n";
constexpr std::string_view kView =
    "<View onClick={() => save.mutate(name, 2)}><Text>{save.error}</Text>"
    "<Text>{save.isPending ? \"saving\" : \"idle\"}</Text></View>";

void test_a_mutation_lowers() {
    const services::ServicesManifest manifest = make_manifest();
    const Lowered lowered = lower(component(kSave, kView), manifest);
    check(lowered.module.has_value(), "a mutation lowers: " + lowered.error);
    if (!lowered.module) {
        return;
    }
    check_eq(lowered.codes, "", "the module validates");
    const ir::Component& form = lowered.module->components.at(0);
    check(form.mutations.size() == 1, "one mutation");
    if (form.mutations.size() != 1) {
        return;
    }
    const ir::Mutation& save = form.mutations[0];
    check_eq(save.id, "mut::save", "the id is mut::<name>");
    check_eq(save.service, "svc::api", "it names the service binding");
    check_eq(save.method, "saveItem", "and the method");
    check(save.params == std::vector<std::string>({"name", "qty"}),
          "the manifest parameter names, in order");
    check_eq(save.pending_state, "state::mut_save_pending", "the pending cell");
    check_eq(save.failed_state, "state::mut_save_failed", "the failed cell");
    check_eq(save.error_state, "state::mut_save_error", "the error cell");
    check(save.invalidates == std::vector<std::string>({"res::count"}), "invalidates the resource");
    check(!save.on_success.empty() && !save.on_error.empty(), "both callbacks became handlers");
    bool has_pending_state = false;
    for (const ir::State& state : form.state) {
        has_pending_state =
            has_pending_state || (state.id == "state::mut_save_pending" && state.type == "bool");
    }
    check(has_pending_state, "the pending cell is a bool state");
    bool has_mutate = false;
    for (const ir::Handler& handler : form.handlers) {
        for (const ir::Action& action : handler.actions) {
            has_mutate = has_mutate || (action.kind == ir::ActionKind::Mutate &&
                                        action.target == "mut::save" && action.args.size() == 2);
        }
    }
    check(has_mutate, "the click handler carries a mutate action with both arguments");
    const std::string json = ir::write_ir_json(*lowered.module);
    check(json.find("\"mutations\"") != std::string::npos &&
              json.find("\"mutate\"") != std::string::npos,
          "the IR JSON carries the entry and the action");
}

void test_a_mutation_without_options_lowers() {
    const services::ServicesManifest manifest = make_manifest();
    const Lowered lowered =
        lower(component("  const ping = useMutation(api.ping);\n",
                        "<View onClick={() => ping.mutate()}><Text>{ping.error}</Text></View>"),
              manifest);
    check(lowered.module.has_value() && lowered.codes.empty(),
          "bare useMutation lowers: " + lowered.error + lowered.codes);
}

void test_diagnostics() {
    const services::ServicesManifest manifest = make_manifest();
    const auto fails = [&](std::string_view body, std::string_view root, std::string_view code,
                           std::string_view what) {
        const Lowered lowered = lower(component(body, root), manifest);
        check(!lowered.module.has_value() && lowered.error.find(code) != std::string::npos,
              std::string(what) + ": " + lowered.error);
    };
    fails("  const save = useMutation({ mutationFn: api.saveItem });\n", "<View />",
          "TESSERA_REACT_HOOK_ARG", "the tanstack single-object form is refused");
    fails("  const save = useMutation(api.saveItem, { retry: 3 });\n", "<View />",
          "TESSERA_REACT_HOOK_ARG", "an option outside V1 names the supported ones");
    fails("  const save = useMutation(api.saveItem, { onSuccess: (r) => setOpen(false) });\n",
          "<View />", "TESSERA_REACT_HOOK_ARG", "a callback with parameters is refused");
    fails("  const save = useMutation(api.saveItem, { invalidates: [name] });\n", "<View />",
          "TESSERA_REACT_HOOK_ARG", "invalidates names resources only");
    fails("  const save = useMutation(api.nope);\n", "<View />", "TESSERA_REACT_SERVICE_METHOD",
          "an unknown service method");
    fails("  useMutation(api.saveItem);\n", "<View />", "TESSERA_REACT_HOOK_FORM",
          "an unbound call is refused");
    fails("  const save = useMutation(api.saveItem);\n",
          "<View onClick={() => save.mutate(name)} />", "TESSERA_REACT_SERVICE_METHOD",
          "the wrong number of mutate arguments");
    fails(std::string(kSave) + "  const label = save.mutate(name, 1);\n", "<View />",
          "TESSERA_REACT_SERVICE_CALL_IN_RENDER", "mutate while rendering");
}

// Issue #1559 step 3: `useMutation` names a service method, so a method the app manifest does not
// list is a compile error that names the hook, the provider and the entry to add. A listed method
// stays clean.
void test_a_missing_provider_names_the_hook_and_the_entry() {
    const services::ServicesManifest manifest = make_manifest();
    const ServiceFile present("ui/Form.tsx",
                              component("  const save = useMutation(api.saveItem);\n", "<View />"),
                              &manifest);
    check(!present.analyzed.has_errors(),
          "a declared mutation provider is not an error: " + present.first_code());
    const ServiceFile missing(
        "ui/Form.tsx", component("  const save = useMutation(api.nope);\n", "<View />"), &manifest);
    check(missing.first_code() == "TESSERA_REACT_SERVICE_METHOD",
          "a missing mutation provider is TESSERA_REACT_SERVICE_METHOD: " + missing.first_code());
    if (!missing.analyzed.diagnostics.empty()) {
        const jsx::Diagnostic& diagnostic = missing.analyzed.diagnostics.front();
        check(diagnostic.message.find("`useMutation` provider `Api.nope`") != std::string::npos,
              "the diagnostic names the hook and the provider: " + diagnostic.message);
        check(diagnostic.message.find("missing from `ui/services.json`") != std::string::npos,
              "the diagnostic names the manifest: " + diagnostic.message);
        check(diagnostic.suggestion.find("\"name\": \"nope\"") != std::string::npos,
              "the suggestion is the method entry to add: " + diagnostic.suggestion);
        check(diagnostic.suggestion.find("`methods` of `Api`") != std::string::npos,
              "the suggestion names the service entry: " + diagnostic.suggestion);
    }
}

} // namespace

int main() {
    test_a_mutation_lowers();
    test_a_mutation_without_options_lowers();
    test_diagnostics();
    test_a_missing_provider_names_the_hook_and_the_entry();
    if (failures == 0) {
        tessera::testing::out() << "lowering mutation tests passed\n";
    }
    return failures == 0 ? 0 : 1;
}

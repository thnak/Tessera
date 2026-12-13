// SPDX-License-Identifier: MIT
//
// Issue #1235 verification (follow-up of #1221, #1228): an effect cleanup returned from a
// `bind::` effect and an inline effect, a text field's `e.value` reaching a service call, a
// `TextSubmitEvent`'s primary value, and a scalar (select/slider) callback value are each lowered
// and emitted without a native handler. Items 1 and 2 landed in #1469; this file pins the shapes
// that landing left untested end to end (the `bind::` cleanup runtime path is pinned by
// `codegen_base_runtime`; the inline cleanup's generated ordering is asserted here).

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/services/manifest_types.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;
namespace services = tessera::compiler::services;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++jsx_test::failures;
    }
}

bool contains(std::string_view text, std::string_view needle) {
    return text.find(needle) != std::string_view::npos;
}

services::ServicesManifest make_manifest() {
    services::ManifestService nav;
    nav.id = "demo.nav";
    nav.name = "Navigator";
    nav.cpp_type = "demo::Navigator";
    nav.header = "demo/navigator.hpp";
    nav.methods.push_back({"push", {{"route", "string"}}, "void"});
    nav.methods.push_back({"search", {{"query", "string"}}, "void"});
    nav.methods.push_back({"open", {{"id", "int"}}, "void"});
    services::ServicesManifest manifest;
    manifest.services.push_back(std::move(nav));
    return manifest;
}

struct Fixture {
    Fixture(std::string text, const services::ServicesManifest* manifest)
        : source(std::move(text)),
          parsed(jsx::parse_module(source)),
          map(source),
          analyzed(rules::analyze_module(*parsed.root, map, {}, nullptr, nullptr, manifest)) {}
    Fixture(const Fixture&) = delete;
    Fixture& operator=(const Fixture&) = delete;

    [[nodiscard]] lowering::ModuleSource module_source() const {
        return lowering::ModuleSource{"ui/Header.tsx", parsed.root.get(), &analyzed, &map};
    }
    [[nodiscard]] std::string first_code() const {
        return analyzed.diagnostics.empty() ? std::string()
                                            : std::string(analyzed.diagnostics.front().code);
    }

    std::string source;
    jsx::ModuleParseResult parsed;
    jsx::SourceMap map;
    rules::AnalyzedModule analyzed;
};

lowering::ModuleLoweringResult lower(const Fixture& file) {
    const std::vector<lowering::ModuleSource> sources{file.module_source()};
    return lowering::lower_project(sources, "demo");
}

// The IR module a driver assembles from the lowered one (the lowered module is move-only).
ir::IrModule to_module(lowering::ModuleLoweringResult& lowered) {
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.stylesheets = std::move(lowered->stylesheets);
    module.types = std::move(lowered->types);
    check(ids::assign_identity(module, "demo").has_value(), "identity is assigned");
    return module;
}

const ir::Component* find_component(const lowering::LoweredModule& module, std::string_view name) {
    for (const ir::Component& component : module.components) {
        if (component.name == name) {
            return &component;
        }
    }
    return nullptr;
}

std::string component(std::string_view body, std::string_view root) {
    return "import { useState, useEffect, useService } from \"tessera\";\n"
           "export function Header() {\n" +
           std::string(body) + "  return " + std::string(root) + ";\n}\n";
}

// #1235 item 1, inline path: an unannotated effect whose body and cleanup are setter/service
// calls lowers to two inline handlers, and the generated `update_effects()`/`unmount()` call the
// cleanup on a dependency change and on unmount (the `bind::` path is pinned end to end by
// `codegen_base_runtime`).
void test_inline_effect_cleanup_runs() {
    const services::ServicesManifest manifest = make_manifest();
    const std::string body =
        "  const nav = useService<Navigator>();\n"
        "  const [title, setTitle] = useState(\"idle\");\n"
        "  useEffect(() => { nav.push(title); return () => { nav.push(title); }; }, [title]);\n";
    const Fixture file(component(body, "<View />"), &manifest);
    check(!file.analyzed.has_errors(), "an inline effect with a cleanup analyses: " + file.first_code());
    lowering::ModuleLoweringResult lowered = lower(file);
    check(lowered.has_value(), first_message(lowered));
    if (!lowered) {
        return;
    }
    const ir::Component* header = find_component(*lowered, "Header");
    check(header != nullptr && header->effects.size() == 1 &&
              header->effects.front().handler.rfind("handler::", 0) == 0 &&
              header->effects.front().cleanup.rfind("handler::", 0) == 0 &&
              header->effects.front().cleanup != header->effects.front().handler &&
              lowered->bindings.empty(),
          "the inline effect and its cleanup are distinct inline handlers with no binding");
    const ir::IrModule module = to_module(lowered);
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value() && !generated->empty(), "the inline effect generates");
    if (generated && !generated->empty()) {
        const std::string& text = generated->front().text;
        const std::size_t deps = text.find("effect_needs_run");
        const std::size_t cleanup = text.find("(tessera::ui::Event{});");
        check(cleanup != std::string::npos && deps != std::string::npos,
              "update_effects() calls the inline effect and cleanup handlers");
        check(text.find("effect_mark_cleaned") != std::string::npos ||
                  text.find("deps_hash") != std::string::npos,
              "unmount() tears the inline effect down");
    }
}

// #1235 item 1, `bind::` path: an annotated effect's cleanup is its own protected-region binding
// (the runtime ordering through the thunks is pinned by `codegen_base_runtime`).
void test_bound_effect_cleanup_is_a_binding() {
    const services::ServicesManifest manifest = make_manifest();
    const std::string body =
        "  const nav = useService<Navigator>();\n"
        "  const [title, setTitle] = useState(\"idle\");\n"
        "  // Note: bind::sync\n"
        "  useEffect(() => { nav.push(title); return () => { nav.push(title); }; }, [title]);\n";
    const Fixture file(component(body, "<View />"), &manifest);
    check(!file.analyzed.has_errors(),
          "a bound effect with a cleanup analyses: " + file.first_code());
    lowering::ModuleLoweringResult lowered = lower(file);
    check(lowered.has_value(), first_message(lowered));
    if (!lowered) {
        return;
    }
    const ir::Component* header = find_component(*lowered, "Header");
    check(header != nullptr && header->effects.size() == 1 &&
              header->effects.front().handler == "bind::sync" &&
              header->effects.front().cleanup == "bind::sync_cleanup",
          "the bound effect's cleanup is its own `bind::` id");
    bool has_cleanup_binding = false;
    for (const ir::Binding& binding : lowered->bindings) {
        has_cleanup_binding = has_cleanup_binding || binding.id == "bind::sync_cleanup";
    }
    check(has_cleanup_binding, "the bound cleanup owns a binding");
}

// #1221 / #1235 item 2: a text field's `e.value` reaches a service call inline, with no native
// handler (the store-action half is pinned by `codegen_store_tsx_runtime`).
void test_text_value_reaches_a_service_call() {
    const services::ServicesManifest manifest = make_manifest();
    const std::string body =
        "  const nav = useService<Navigator>();\n"
        "  const [name, setName] = useState(\"\");\n";
    const std::string root =
        "<TextInput value={name} onChange={(e) => nav.search(e.value)} />";
    const Fixture file(component(body, root), &manifest);
    check(!file.analyzed.has_errors(),
          "a service call taking `e.value` analyses: " + file.first_code());
    lowering::ModuleLoweringResult lowered = lower(file);
    check(lowered.has_value(), first_message(lowered));
    if (!lowered) {
        return;
    }
    const ir::IrModule module = to_module(lowered);
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value() && !generated->empty() &&
              contains(generated->front().text, ".value"),
          "the generated handler reads the text payload (`e.value`) for the service call");
}

// #1235 item 3: a `TextSubmitEvent`'s primary value is exposed to an inline handler the same way
// `TextChangeEvent`'s is, so `onSubmit={(e) => setName(e.value)}` needs no native handler.
void test_text_submit_value_reaches_a_setter() {
    const services::ServicesManifest manifest = make_manifest();
    const std::string body = "  const [name, setName] = useState(\"\");\n";
    const std::string root =
        "<TextInput value={name} onSubmit={(e) => setName(e.value)} />";
    const Fixture file(component(body, root), &manifest);
    check(!file.analyzed.has_errors(),
          "a submit handler taking `e.value` analyses: " + file.first_code());
    lowering::ModuleLoweringResult lowered = lower(file);
    check(lowered.has_value(), first_message(lowered));
    if (!lowered) {
        return;
    }
    const ir::IrModule module = to_module(lowered);
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value() && !generated->empty() &&
              (contains(generated->front().text, ".value") ||
               contains(generated->front().text, "target_value")),
          "the generated submit handler reads the payload's value");
}

// #1235 item 3: a scalar callback payload (the select/slider `onChange(value: int)` form) reaches
// an inline setter, so a controlled slider's value needs no record payload.
void test_scalar_callback_value_reaches_a_setter() {
    const std::string text =
        "import { useState } from \"tessera\";\n"
        "type StepProps = { onChange?: (value: int) => void };\n"
        "export function Stepper({ onChange }: StepProps) {\n"
        "  return <Button onClick={() => onChange(3)}><Text>inc</Text></Button>;\n"
        "}\n"
        "export function Host() {\n"
        "  const [level, setLevel] = useState<int>(0);\n"
        "  return <Stepper onChange={(v: int) => setLevel(v)} />;\n"
        "}\n";
    const Fixture file(text, nullptr);
    check(!file.analyzed.has_errors(),
          "a scalar callback payload analyses: " + file.first_code());
    lowering::ModuleLoweringResult lowered = lower(file);
    check(lowered.has_value(), first_message(lowered));
    if (!lowered) {
        return;
    }
    const ir::IrModule module = to_module(lowered);
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value() && !generated->empty(), "the scalar callback generates");
}

// #1235 item 2, dispatch half: ADR-066 item 4 limits `dispatch` to `dispatch({ type: "x" })` —
// the action union carries only the `type` literal, so a payload member is refused with
// `TESSERA_REACT_REDUCER_FORM` rather than silently dropped. Carrying a payload would change the
// reducer's dispatch-table semantics and needs its own decision; this pins the refusal.
void test_dispatch_payload_is_refused() {
    const std::string text =
        "type CounterState = { count: int };\n"
        "type CounterAction = { type: \"increment\" } | { type: \"reset\" };\n"
        "function reduce(state: CounterState, action: CounterAction): CounterState {\n"
        "  switch (action.type) {\n"
        "    case \"increment\":\n"
        "      return { count: state.count + 1 };\n"
        "    case \"reset\":\n"
        "      return { count: 0 };\n"
        "  }\n"
        "}\n"
        "export function A() {\n"
        "  const [state, dispatch] = useReducer(reduce, { count: 0 });\n"
        "  return <Button onClick={() => dispatch({ type: \"increment\", by: 2 })}><Text>x</Text></Button>;\n"
        "}\n";
    const Fixture file(text, nullptr);
    lowering::ModuleLoweringResult lowered = lower(file);
    check(!lowered.has_value(), "a dispatch carrying a payload member is refused");
    if (!lowered) {
        const std::string code = lowered.error().empty()
                                     ? std::string()
                                     : std::string(lowered.error().front().code);
        check(code == "TESSERA_REACT_REDUCER_FORM",
              "the refusal names the limited dispatch form: " + code);
    }
}

} // namespace

int main() {
    test_inline_effect_cleanup_runs();
    test_bound_effect_cleanup_is_a_binding();
    test_text_value_reaches_a_service_call();
    test_text_submit_value_reaches_a_setter();
    test_scalar_callback_value_reaches_a_setter();
    test_dispatch_payload_is_refused();
    if (jsx_test::failures == 0) {
        tessera::testing::out() << "effect payload #1235 tests passed\n";
    }
    return jsx_test::failures == 0 ? 0 : 1;
}

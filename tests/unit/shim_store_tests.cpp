// SPDX-License-Identifier: MIT
//
// The zustand `create` shim, front-end half (docs/specs/store-i18n-shims-v1.md section 3,
// docs/design/store-i18n-shims.md; issue #1045): a store declaration, the hook rewrite, the
// lowering to the ordinary service and observable constructs, and the diagnostic of every form
// outside the table. The generated C++ store service is not part of this slice.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"
#include "tessera/compiler/rules/store_service.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace lowering_module_test;

struct StoreFile {
    explicit StoreFile(std::string text)
        : source(std::move(text)),
          parsed(jsx::parse_module(source)),
          map(source),
          sink(map, jsx::Limits{}) {
        if (parsed.root != nullptr) {
            metrics = jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
            analyzed = rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr,
                                             &metrics.call_sites);
        }
    }
    StoreFile(const StoreFile&) = delete;
    StoreFile& operator=(const StoreFile&) = delete;

    [[nodiscard]] std::string first_code() const {
        for (const jsx::Diagnostic& diagnostic : sink.diagnostics()) {
            if (diagnostic.severity == jsx::Severity::Error) {
                return std::string(diagnostic.code);
            }
        }
        for (const jsx::Diagnostic& diagnostic : analyzed.diagnostics) {
            if (diagnostic.severity == jsx::Severity::Error) {
                return std::string(diagnostic.code);
            }
        }
        return parsed.ok() ? std::string() : codes(parsed);
    }
    [[nodiscard]] lowering::ModuleSource module_source() const {
        return lowering::ModuleSource{"ui/Badge.tsx", parsed.root.get(), &analyzed, &map};
    }

    std::string source;
    jsx::ModuleParseResult parsed;
    jsx::SourceMap map;
    jsx::DiagnosticSink sink;
    jsx::ExpansionMetrics metrics;
    rules::AnalyzedModule analyzed;
};

constexpr std::string_view kImports =
    "import { create } from \"zustand\";\nimport { useState } from \"tessera\";\n";
constexpr std::string_view kRecord = "type Cart = { count: int; label: string };\n";
constexpr std::string_view kStore = "const useCart = create<Cart>()((set, get) => ({\n"
                                    "  count: 0,\n"
                                    "  label: \"cart\",\n"
                                    "  add: (n: int) => set((s) => ({ count: s.count + n })),\n"
                                    "  reset: () => set({ count: 0 }),\n"
                                    "}));\n";

std::string app(std::string_view store, std::string_view body, std::string_view root) {
    return std::string(kImports) + std::string(kRecord) + std::string(store) +
           "export function Badge() {\n" + std::string(body) + "  return " + std::string(root) +
           ";\n}\n";
}

constexpr std::string_view kReads =
    "  const count = useCart((s) => s.count);\n  const label = useCart((s) => s.label);\n";

struct Lowered {
    explicit Lowered(std::string text)
        : file(std::move(text)) {
        check(file.first_code().empty(), "no error: " + file.first_code());
        const std::vector<lowering::ModuleSource> sources{file.module_source()};
        result = lowering::lower_project(sources, "badge");
        check(result.has_value(), first_message(result));
        if (result) {
            badge = find_component(*result, "Badge");
        }
    }
    StoreFile file;
    lowering::ModuleLoweringResult result = std::unexpected(lowering::NodeLoweringErrors{});
    const ir::Component* badge = nullptr;
};

void expect_code(std::string_view what, const std::string& text, std::string_view code) {
    const StoreFile file(text);
    check(file.first_code() == code,
          std::string(what) + ": expected " + std::string(code) + ", got " + file.first_code());
}

void test_the_declaration_is_recorded() {
    const StoreFile file(app(kStore, std::string(kReads), "<View />"));
    check(file.first_code().empty(), "a store module analyses: " + file.first_code());
    check(file.parsed.root->stores.size() == 1, "one store");
    if (file.parsed.root->stores.size() != 1) {
        return;
    }
    const jsx::StoreDecl& store = file.parsed.root->stores[0];
    check(store.hook == "useCart" && store.name == "CartStore" && store.state_type == "Cart",
          "the hook, the service name and the record type");
    check(store.fields.size() == 2 && store.actions.size() == 2, "two fields and two actions");
    check(store.find_action("add") != nullptr && store.find_action("add")->params.size() == 1 &&
              store.find_action("add")->param_types[0] == "int",
          "an action keeps its typed parameter");
    const auto service = rules::make_store_service(store);
    check(service.name == "CartStore" && service.observables.size() == 1 &&
              service.observables[0].name == "state" && service.observables[0].type == "Cart" &&
              service.methods.size() == 2 && service.find_method("reset") != nullptr,
          "the derived service: one observable, one method per action");
    for (const jsx::ModuleItem& item : file.parsed.root->items) {
        check(item.name != "useCart", "the const item is removed from the module");
    }
}

void test_a_selector_lowers_to_an_observable_read() {
    Lowered lowered(app(kStore, std::string(kReads), "<Text>{label}</Text>"));
    check(lowered.badge != nullptr, "the component lowers");
    if (lowered.badge == nullptr) {
        return;
    }
    check(lowered.badge->services.size() == 1 &&
              lowered.badge->services[0].registry_id == "tessera.store.CartStore" &&
              lowered.badge->services[0].type == "tessera::store::CartStore",
          "the requirement is the generated store service, with no ui/services.json");
    check(lowered.badge->observables.size() == 1, "one observable however many selectors read it");
}

void test_an_action_selector_lowers_to_a_service_call() {
    Lowered lowered(app(
        kStore, "  const add = useCart((s) => s.add);\n  const reset = useCart((s) => s.reset);\n",
        "<View onClick={() => { add(2); reset(); }} />"));
    check(lowered.badge != nullptr, "the component lowers");
    if (lowered.badge == nullptr || lowered.badge->handlers.empty()) {
        check(false, "a handler lowers");
        return;
    }
    const auto& actions = lowered.badge->handlers[0].actions;
    check(actions.size() == 2 && actions[0].kind == ir::ActionKind::CallService &&
              actions[0].method == "add" && actions[0].args.size() == 1 &&
              actions[1].method == "reset",
          "add(2) and reset() are service calls");
    check(lowered.badge->observables.empty(), "an action-only component subscribes to nothing");
}

void test_a_nested_field_path() {
    Lowered lowered(
        std::string(kImports) + "type Pos = { x: int };\ntype Game = { pos: Pos };\n" +
        "const useGame = create<Game>()((set) => ({ pos: { x: 1 }, go: () => set({ pos: { x: 2 } "
        "}) }));\n"
        "export function Badge() {\n  const x = useGame((s) => s.pos.x);\n  return <View />;\n}\n");
    check(lowered.badge != nullptr && lowered.badge->observables.size() == 1,
          "s.pos.x is a read of the record field of the observable");
}

void test_the_hook_forms_outside_the_table() {
    const auto in = [](std::string_view body) { return app(kStore, body, "<View />"); };
    expect_code("the whole state", in("  const all = useCart();\n"), "TESSERA_SHIM_FORM");
    expect_code("an identity selector", in("  const all = useCart((s) => s);\n"),
                "TESSERA_SHIM_FORM");
    expect_code("a computed selector", in("  const d = useCart((s) => s.count * 2);\n"),
                "TESSERA_SHIM_FORM");
    expect_code("an unknown field", in("  const d = useCart((s) => s.nope);\n"),
                "TESSERA_SHIM_FORM");
    expect_code("a destructured binding", in("  const { a } = useCart((s) => s.count);\n"),
                "TESSERA_SHIM_FORM");
    expect_code("an action path", in("  const d = useCart((s) => s.add.x);\n"),
                "TESSERA_SHIM_FORM");
    expect_code("a store hook called in a handler",
                app(kStore, "", "<View onClick={() => useCart((s) => s.count)} />"),
                "TESSERA_SHIM_FORM");
    expect_code(
        "a store hook in a custom hook",
        app(kStore, "", "<View />") +
            "function useTwice() {\n  const c = useCart((s) => s.count);\n  return { c };\n}\n",
        "TESSERA_SHIM_FORM");
}

void test_the_create_forms_outside_the_table() {
    const auto store = [](std::string_view text) { return app(text, "", "<View />"); };
    expect_code("the uncurried form",
                store("const useCart = create<Cart>((set) => ({ count: 0 }));\n"),
                "TESSERA_SHIM_FORM");
    expect_code("no type argument", store("const useCart = create()((set) => ({ count: 0 }));\n"),
                "TESSERA_SHIM_FORM");
    expect_code("an undeclared record",
                store("const useCart = create<Nope>()((set) => ({ count: 0 }));\n"),
                "TESSERA_SHIM_FORM");
    expect_code("a computed initial value",
                store("const useCart = create<Cart>()((set) => ({ count: 1 + 1 }));\n"),
                "TESSERA_SHIM_FORM");
    expect_code("a hook that is not named use...",
                store("const cart = create<Cart>()((set) => ({ count: 0 }));\n"),
                "TESSERA_SHIM_FORM");
    expect_code("a side effect in an action",
                store("const useCart = create<Cart>()((set) => ({ count: 0, "
                      "go: () => set({ count: fetch(1) }) }));\n"),
                "TESSERA_SHIM_FORM");
    expect_code(
        "a statement that is not set",
        store("const useCart = create<Cart>()((set) => ({ count: 0, go: () => fetch(1) }));\n"),
        "TESSERA_SHIM_FORM");
    expect_code("an untyped action parameter",
                store("const useCart = create<Cart>()((set) => ({ count: 0, "
                      "go: (n) => set({ count: n }) }));\n"),
                "TESSERA_SHIM_FORM");
    expect_code("a middleware wrapper is not the curried form",
                store("const useCart = create<Cart>()(persist((set) => ({ count: 0 })));\n"),
                "TESSERA_SHIM_FORM");
}

void test_a_file_without_a_store_is_untouched() {
    const StoreFile file(
        "import { create } from \"zustand\";\nexport function Badge() { return <View />; }\n");
    check(file.first_code().empty() && file.parsed.root->stores.empty(),
          "importing create without declaring a store is not an error");
}

} // namespace

int main() {
    test_the_declaration_is_recorded();
    test_a_selector_lowers_to_an_observable_read();
    test_an_action_selector_lowers_to_a_service_call();
    test_a_nested_field_path();
    test_the_hook_forms_outside_the_table();
    test_the_create_forms_outside_the_table();
    test_a_file_without_a_store_is_untouched();
    return finish("shim_store");
}

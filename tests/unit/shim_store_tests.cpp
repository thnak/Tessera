// SPDX-License-Identifier: MIT
//
// The zustand `create` shim, front-end half (docs/specs/store-i18n-shims-v1.md section 3,
// docs/design/store-i18n-shims.md; issue #1045): a store declaration, the hook rewrite, the
// lowering to the ordinary service and observable constructs, and the diagnostic of every form
// outside the table, and (issue #1102) the IR `stores` list and the generated service header. The
// generated class itself is compiled and driven by `codegen_store_tsx_runtime`.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/ir_json.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"
#include "tessera/compiler/rules/store_service.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;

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

// #1222: `boolean` is the TypeScript spelling of the IR `bool`, so an action parameter written
// either way takes a boolean literal.
void test_a_boolean_action_parameter_takes_a_literal() {
    constexpr std::string_view store = "type Ui = { dark: bool };\n"
                                       "const useUi = create<Ui>()((set, get) => ({\n"
                                       "  dark: false,\n"
                                       "  setDark: (d: boolean) => set({ dark: d }),\n"
                                       "}));\n";
    const StoreFile file(std::string(kImports) + std::string(store) +
                         "export function Badge() {\n"
                         "  const setDark = useUi((s) => s.setDark);\n"
                         "  return <View onClick={() => setDark(false)} />;\n}\n");
    check(file.first_code().empty(), "setDark(false) is accepted: " + file.first_code());
    check(file.parsed.root->stores.size() == 1 &&
              file.parsed.root->stores[0].find_action("setDark") != nullptr &&
              file.parsed.root->stores[0].find_action("setDark")->param_types[0] == "bool",
          "the parameter is recorded as the IR type");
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

ir::IrModule module_of(Lowered& lowered) {
    ir::IrModule module;
    module.name = "badge";
    module.components = std::move(lowered.result->components);
    module.types = std::move(lowered.result->types);
    module.stores = std::move(lowered.result->stores);
    return module;
}

void test_the_store_lowers_to_the_ir_stores_list() {
    Lowered lowered(app(kStore, std::string(kReads), "<Text>{label}</Text>"));
    if (!lowered.result) {
        return;
    }
    check(lowered.result->stores.size() == 1, "one store in the IR");
    if (lowered.result->stores.size() != 1) {
        return;
    }
    const ir::Store& store = lowered.result->stores[0];
    check(store.id == "tessera.store.CartStore" && store.name == "CartStore" &&
              store.state_type == "Cart",
          "the identity matches the derived service");
    check(store.initial != nullptr && store.initial->kind == ir::ExprKind::Record &&
              store.initial->type == "Cart" && store.initial->fields.size() == 2 &&
              store.initial->fields[0].name == "count" && store.initial->fields[1].name == "label",
          "the seed is a record of the declared members in member order");
    check(store.actions.size() == 2 && store.actions[0].name == "add" &&
              store.actions[0].params.size() == 1 && store.actions[0].params[0].name == "n" &&
              store.actions[0].sets.size() == 1 && store.actions[0].sets[0].fields.size() == 1 &&
              store.actions[0].sets[0].fields[0].name == "count",
          "an action keeps its parameters and the member each set writes");
    const ir::Expr* sum = store.actions[0].sets[0].fields[0].value.get();
    check(sum != nullptr && sum->kind == ir::ExprKind::Binary && sum->operands.size() == 2 &&
              sum->operands[0]->kind == ir::ExprKind::Ref &&
              sum->operands[0]->id == "state.count" && sum->operands[1]->id == "n",
          "s.count reads the state and n reads the parameter");
    ir::IrModule module = module_of(lowered);
    for (const ir::IrDiagnostic& diagnostic : ir::validate(module)) {
        if (diagnostic.code == "TESSERA_IR_MISSING_ID") {
            continue; // identity is assigned by the driver, after lowering
        }
        check(false, "no validation finding: " + diagnostic.code + ": " + diagnostic.message);
    }
    const std::string json = ir::write_ir_json(module);
    check(json.find("\"stores\"") != std::string::npos &&
              json.find("\"stateType\": \"Cart\"") != std::string::npos,
          "the IR JSON lists the store");
    ir::IrModule empty;
    empty.name = "badge";
    check(ir::write_ir_json(empty).find("\"stores\"") == std::string::npos,
          "a module without a store writes no stores field");
}

void test_get_and_a_state_parameter_name_resolve_to_the_state() {
    Lowered lowered(app(
        "const useCart = create<Cart>()((set, get) => ({\n"
        "  count: 1, label: \"a\",\n"
        "  twice: () => set({ count: get().count * 2 }),\n"
        "  both: () => { set((cart) => ({ count: cart.count + 1 })); set({ label: \"b\" }); },\n"
        "}));\n",
        std::string(kReads), "<Text>{label}</Text>"));
    if (!lowered.result || lowered.result->stores.size() != 1) {
        check(false, "the store lowers");
        return;
    }
    const ir::Store& store = lowered.result->stores[0];
    check(store.actions[0].sets[0].fields[0].value->operands[0]->id == "state.count",
          "get().count reads the state");
    check(store.actions[1].sets.size() == 2 &&
              store.actions[1].sets[0].fields[0].value->operands[0]->id == "state.count",
          "a differently named callback parameter reads the state; two sets stay two sets");
}

void test_an_action_codegen_header() {
    Lowered lowered(app(kStore, std::string(kReads), "<Text>{label}</Text>"));
    if (!lowered.result) {
        return;
    }
    ir::IrModule module = module_of(lowered);
    const codegen::CodegenResult generated = codegen::generate(module);
    check(generated.has_value(), "the module generates");
    if (!generated) {
        return;
    }
    const codegen::GeneratedFile* header = nullptr;
    for (const codegen::GeneratedFile& file : *generated) {
        if (file.path == "CartStore.store.hpp") {
            header = &file;
        }
    }
    check(header != nullptr, "one flat service header per store");
    if (header == nullptr) {
        return;
    }
    const auto has = [&](std::string_view text) {
        return header->text.find(text) != std::string::npos;
    };
    check(has("class CartStore final") && has("service_id(\"tessera.store.CartStore\")") &&
              has("Observable<State>& state()") && has("void add(int n)") &&
              has("next.count = static_cast<int>((current.count + n));") &&
              has("using State = badge::gen::Cart;") && has(".count = 0") &&
              has("state_.set(std::move(next));"),
          "the class seeds the observable and applies each set");
    ir::IrModule bad = module_of(lowered);
    bad.stores.clear();
    check(codegen::generate(bad).has_value(), "a module without a store emits no store file");
}

// Issue #1114: a record store splits into one dirty bit per field. A component that reads only
// `count` depends on that leaf's bit, and its subscription diffs the previous state and marks the
// leaves that changed.
void test_a_selector_depends_on_one_field_bit() {
    Lowered lowered(
        app(kStore, "  const count = useCart((s) => s.count);\n", "<Text>{count}</Text>"));
    if (!lowered.result) {
        return;
    }
    ir::IrModule module = module_of(lowered);
    const codegen::CodegenResult generated = codegen::generate(module);
    check(generated.has_value(), "the module generates");
    if (!generated) {
        return;
    }
    std::string all;
    for (const codegen::GeneratedFile& file : *generated) {
        all += file.text;
    }
    const auto has = [&](std::string_view text) { return all.find(text) != std::string::npos; };
    check(has("kBit_obs_store_cart_state_count") && has("kBit_obs_store_cart_state_label"),
          "one dirty bit per field of the state record");
    check(has("reads: obs::store_cart_state.count."),
          "the text binding reads the bit of the selected field only");
    check(has("value.count != owner->obs_store_cart_state_prev_.count"),
          "the subscription marks a field only when it changed");
}

void test_a_store_the_record_does_not_cover() {
    const auto lower_code = [](std::string_view store) {
        const StoreFile file(app(store, "", "<View />"));
        const std::vector<lowering::ModuleSource> sources{file.module_source()};
        const auto result = lowering::lower_project(sources, "badge");
        return result ? std::string() : std::string(result.error().front().code);
    };
    check(lower_code("const useCart = create<Cart>()((set) => ({ count: 0, label: \"a\", "
                     "go: () => set({ nope: 1 }) }));\n") == "TESSERA_IR_RECORD_VALUE",
          "an action that sets a member the record lacks");
    check(lower_code("const useCart = create<Cart>()((set) => ({ count: 0 }));\n") ==
              "TESSERA_IR_RECORD_VALUE",
          "a seed that leaves a required member out");
    check(lower_code("const useCart = create<Cart>()((set) => ({ count: 0, label: \"a\", "
                     "go: (n: int) => set({ count: m }) }));\n") == "TESSERA_IR_UNRESOLVED",
          "a name that is neither the state nor a parameter");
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
    test_a_boolean_action_parameter_takes_a_literal();
    test_a_nested_field_path();
    test_the_hook_forms_outside_the_table();
    test_the_create_forms_outside_the_table();
    test_the_store_lowers_to_the_ir_stores_list();
    test_get_and_a_state_parameter_name_resolve_to_the_state();
    test_an_action_codegen_header();
    test_a_selector_depends_on_one_field_bit();
    test_a_store_the_record_does_not_cover();
    test_a_file_without_a_store_is_untouched();
    return finish("shim_store");
}

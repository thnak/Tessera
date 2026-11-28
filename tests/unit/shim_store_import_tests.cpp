// SPDX-License-Identifier: MIT
//
// The zustand shim across files and under an aliased import (issues #1113 and #1115): a store
// declared in one file is used by a component of another, and `create` may be imported under
// another name and still take its type argument.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace lowering_module_test;

struct Unit {
    Unit(std::string file_path, std::string text)
        : path(std::move(file_path)),
          source(std::move(text)),
          parsed(jsx::parse_module(source)),
          map(source),
          sink(map, jsx::Limits{}) {}
    Unit(const Unit&) = delete;
    Unit& operator=(const Unit&) = delete;

    void finish() {
        metrics = jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
        analyzed =
            rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr, &metrics.call_sites);
    }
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
        return lowering::ModuleSource{path, parsed.root.get(), &analyzed, &map};
    }

    std::string path;
    std::string source;
    jsx::ModuleParseResult parsed;
    jsx::SourceMap map;
    jsx::DiagnosticSink sink;
    jsx::ExpansionMetrics metrics;
    rules::AnalyzedModule analyzed;
};

constexpr std::string_view kCart = "import { create } from \"zustand\";\n"
                                   "export type Cart = { count: int; label: string };\n"
                                   "export const useCart = create<Cart>()((set) => ({\n"
                                   "  count: 0,\n"
                                   "  label: \"cart\",\n"
                                   "  add: (n: int) => set((s) => ({ count: s.count + n })),\n"
                                   "}));\n";

std::string badge(std::string_view import_line) {
    return std::string(import_line) +
           "export function Badge() {\n"
           "  const count = useCart((s) => s.count);\n"
           "  const add = useCart((s) => s.add);\n"
           "  return <Button onClick={() => add(1)}><Text>{count}</Text></Button>;\n"
           "}\n";
}

void test_a_store_from_another_file() {
    Unit cart("ui/cart.tsx", std::string(kCart));
    Unit page("ui/Badge.tsx", badge("import { useCart } from \"./cart\";\n"));
    check(cart.parsed.root != nullptr && page.parsed.root != nullptr, "both files parse");
    if (cart.parsed.root == nullptr || page.parsed.root == nullptr) {
        return;
    }
    cart.finish();
    jsx::import_stores(*page.parsed.root, *cart.parsed.root, "./cart");
    page.finish();
    check(cart.first_code().empty(), "the declaring file analyses: " + cart.first_code());
    check(page.first_code().empty(), "the importing file analyses: " + page.first_code());
    check(page.parsed.root->stores.empty() && page.parsed.root->imported_stores.size() == 1,
          "the importer declares nothing and imports one store");
    for (const jsx::ModuleItem& item : page.parsed.root->items) {
        check(item.kind != jsx::ItemKind::Import, "the store import is dropped");
    }
    const std::vector<lowering::ModuleSource> sources{cart.module_source(), page.module_source()};
    const auto result = lowering::lower_project(sources, "badge");
    check(result.has_value(), first_message(result));
    if (!result) {
        return;
    }
    check(result->stores.size() == 1 && result->stores[0].name == "CartStore",
          "the IR carries the store once");
    const ir::Component* component = find_component(*result, "Badge");
    check(component != nullptr && component->services.size() == 1 &&
              component->services[0].type == "tessera::store::CartStore",
          "the component requires the derived store service");
}

void test_an_aliased_import_and_a_renamed_hook() {
    Unit cart("ui/cart.tsx", std::string(kCart));
    Unit page("ui/Badge.tsx", "import { useCart as useBag } from \"./cart\";\n"
                              "export function Badge() {\n"
                              "  const count = useBag((s) => s.count);\n"
                              "  return <Text>{count}</Text>;\n"
                              "}\n");
    if (cart.parsed.root == nullptr || page.parsed.root == nullptr) {
        check(false, "both files parse");
        return;
    }
    cart.finish();
    jsx::import_stores(*page.parsed.root, *cart.parsed.root, "./cart");
    page.finish();
    check(page.first_code().empty(), "an aliased store import analyses: " + page.first_code());
}

void test_a_file_that_imports_no_store_is_unchanged() {
    Unit cart("ui/cart.tsx", std::string(kCart));
    Unit page("ui/Badge.tsx", "export function Badge() { return <Text>x</Text>; }\n");
    cart.finish();
    jsx::import_stores(*page.parsed.root, *cart.parsed.root, "./cart");
    check(page.parsed.root->imported_stores.empty(), "nothing is bound without an import");
}

void test_an_aliased_create_takes_type_arguments() {
    Unit file("ui/Badge.tsx", "import { create as makeStore } from \"zustand\";\n"
                              "type Cart = { count: int };\n"
                              "const useCart = makeStore<Cart>()((set) => ({ count: 0, "
                              "bump: () => set((s) => ({ count: s.count + 1 })) }));\n"
                              "export function Badge() {\n"
                              "  const count = useCart((s) => s.count);\n"
                              "  return <Text>{count}</Text>;\n"
                              "}\n");
    check(file.parsed.root != nullptr, "an aliased create with a type argument parses: " +
                                           (file.parsed.root ? std::string() : codes(file.parsed)));
    if (file.parsed.root == nullptr) {
        return;
    }
    file.finish();
    check(file.first_code().empty(), "it analyses: " + file.first_code());
    check(file.parsed.root->stores.size() == 1, "the aliased create declares a store");
}

} // namespace

int main() {
    test_a_store_from_another_file();
    test_an_aliased_import_and_a_renamed_hook();
    test_a_file_that_imports_no_store_is_unchanged();
    test_an_aliased_create_takes_type_arguments();
    return finish("shim_store_import");
}

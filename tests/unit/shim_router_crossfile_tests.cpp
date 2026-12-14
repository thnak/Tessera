// SPDX-License-Identifier: MIT
//
// Cross-file `useOutletContext<T>` (issue #1187 item 1): `T` declared in `types.tsx` and imported
// by the reader `screen.tsx`. The reader synthesizes `OutletContext_<T>` from the declaring file's
// cloned record shape and canonicalizes to the declaring record's name, so the reader and the
// layout's provider converge on one context identity and the lowering's project-wide record table
// resolves the type. Negative pins: undeclared type, imported record with a member the zero value
// cannot cover, imported non-record alias, and a cyclic import that still terminates.

#include "shim_router_test_support.hpp"

#include <string>
#include <string_view>

namespace {

using namespace shim_test;

// #1187 item 1: `T` declared in `types.tsx` and imported by the reader. The reader synthesizes
// `OutletContext_Row` from the declaring file's alias; lowering resolves `Row` to the one project
// record, so the consumer and the provider agree on the context name and the record type.
std::string cross_file_declaring() {
    return "export type Row = { id: string; count: int };\n";
}

std::string cross_file_reader(std::string_view read_type, std::string_view import_names) {
    return std::string("import { Routes, Route, Outlet, useOutletContext } from "
                       "\"react-router-dom\";\n"
                       "import { Children } from \"tessera\";\n"
                       "import { ") +
           std::string(import_names) +
           " } from \"./types\";\n"
           "export type LayoutProps = { children: Children };\n"
           "export function Layout({ children }: LayoutProps) {\n"
           "  const ctx: " +
           std::string(read_type) +
           " = { id: \"a\", count: 2 };\n"
           "  return <View><Outlet context={ctx} /></View>;\n}\n"
           "export function Screen() {\n"
           "  const row = useOutletContext<" +
           std::string(read_type) +
           ">();\n"
           "  return <Text>{row.id}</Text>;\n}\n"
           "export function Nav() {\n  return <Routes><Route path=\"/o\" element={<Layout />}>"
           "<Route index element={<Screen />} /></Route></Routes>;\n}\n";
}

void test_cross_file_outlet_context_lowers() {
    const CrossFileLowered lowered(cross_file_declaring(), cross_file_reader("Row", "Row"));
    check(lowered.nav != nullptr, "an imported outlet context type lowers");
    if (lowered.nav == nullptr || !lowered.cross.result) {
        return;
    }
    const ir::Component* layout = find_component(*lowered.cross.result, "Layout");
    const ir::Component* screen = find_component(*lowered.cross.result, "Screen");
    check(layout != nullptr && layout->root.children.size() == 1 &&
              layout->root.children[0].provider == "OutletContext_Row",
          "the layout provides OutletContext_Row");
    check(screen != nullptr && screen->environment.size() == 1 &&
              screen->environment[0].provider == "context:OutletContext_Row" &&
              screen->environment[0].type == "Row",
          "the cross-file reader consumes the same context as the layout's provider");
}

// Convergence (#1187 item 1): the reader's context is `OutletContext_<canonical>` and its
// `ir_type` the declaring record's name, so a same-file reader and a cross-file reader of `Row`
// push and pop on the one identity. The provider value (here the record literal `{ id: "a", ... }`)
// reaches the reader; only a provider-less read falls back to the synthesized zero default.
void test_cross_file_outlet_context_converges_on_canonical_name() {
    const CrossFileLowered lowered(cross_file_declaring(), cross_file_reader("R", "Row as R"));
    check(lowered.nav != nullptr, "an `as`-aliased imported type lowers");
    if (lowered.nav == nullptr || !lowered.cross.result) {
        return;
    }
    const ir::Component* screen = find_component(*lowered.cross.result, "Screen");
    check(screen != nullptr && screen->environment.size() == 1 &&
              screen->environment[0].provider == "context:OutletContext_Row" &&
              screen->environment[0].type == "Row",
          "the alias canonicalizes to the declaring record's `OutletContext_Row`");
}

void test_rejected_cross_file_outlet_context_forms() {
    // Neither declared nor imported: still the named form error (#1187 item 1 negative pin).
    CrossFileOutlet undeclared(cross_file_declaring(),
                               "import { useOutletContext } from \"react-router-dom\";\n"
                               "export function Screen() {\n"
                               "  const row = useOutletContext<Row>();\n"
                               "  return <Text>x</Text>;\n}\n");
    check(undeclared.finish() == "TESSERA_SHIM_FORM",
          "an undeclared outlet context type is still rejected");
    // Imported but not a record or scalar the zero value can cover: named refusal.
    CrossFileOutlet bad_member("export type Row = { tint: list<int> };\n",
                               "import { useOutletContext } from \"react-router-dom\";\n"
                               "import { Row } from \"./types\";\n"
                               "export function Screen() {\n"
                               "  const row = useOutletContext<Row>();\n"
                               "  return <Text>x</Text>;\n}\n");
    check(bad_member.finish() == "TESSERA_SHIM_FORM",
          "an imported record with a member the zero cannot cover is refused by name");
    CrossFileOutlet not_a_record("export type Row = string;\n",
                                 "import { useOutletContext } from \"react-router-dom\";\n"
                                 "import { Row } from \"./types\";\n"
                                 "export function Screen() {\n"
                                 "  const row = useOutletContext<Row>();\n"
                                 "  return <Text>x</Text>;\n}\n");
    check(not_a_record.finish() == "TESSERA_SHIM_FORM",
          "an imported alias that is neither a scalar nor a record is refused by name");
}

void test_outlet_import_cycle_terminates() {
    // The drivers' visiting set forbids a cycle; the binding here is one-directional by
    // construction, but the declared invariant is that a cyclic import still terminates the pass.
    CrossFileOutlet cycle(
        "export type Row = { id: string };\nimport { Other } from \"./screen\";\n",
        "import { useOutletContext } from \"react-router-dom\";\n"
        "import { Row } from \"./types\";\n"
        "export function Screen() {\n"
        "  const row = useOutletContext<Row>();\n"
        "  return <Text>{row.id}</Text>;\n}\n");
    check(cycle.finish().empty(), "a cyclic import between the two files terminates the pass");
}


} // namespace

int main() {
    test_cross_file_outlet_context_lowers();
    test_cross_file_outlet_context_converges_on_canonical_name();
    test_rejected_cross_file_outlet_context_forms();
    test_outlet_import_cycle_terminates();
    return finish("shim_router_crossfile");
}

// SPDX-License-Identifier: MIT
//
// The nested-route half of the react-router shim (docs/specs/router-shim-v1.md sections 4.1 and
// 4.3, issue #1118): `useParams` as keyed observable reads, `Outlet` as the layout's children slot,
// and nested/index `Route` mapped onto the flat patterns of the app root's table. One test per
// accepted form and one per rejected form.

#include "shim_router_test_support.hpp"

#include <functional>
#include <string>
#include <string_view>

namespace {

using namespace shim_test;

constexpr std::string_view kParamsImport = "import { useParams } from \"react-router-dom\";";

void test_use_params_reads_a_keyed_observable_per_name() {
    Lowered lowered(app("import { useParams as useP } from \"react-router\";",
                        "  const { oid, slug: name } = useP();\n", "<Text>{oid + name}</Text>"));
    check(lowered.nav != nullptr, "the component lowers");
    if (lowered.nav == nullptr) {
        return;
    }
    check(lowered.nav->services.size() == 1 &&
              lowered.nav->services[0].registry_id == "tessera.router",
          "the built-in router service is required, with no ui/services.json");
    check(lowered.nav->observables.size() == 2, "one keyed read per destructured name");
    if (lowered.nav->observables.size() != 2) {
        return;
    }
    const ir::Observable& oid = lowered.nav->observables[0];
    const ir::Observable& name = lowered.nav->observables[1];
    check(oid.member == "param" && oid.keyed && oid.key == "oid" && oid.type == "string" &&
              oid.id == "obs::oid",
          "oid reads param(\"oid\")");
    check(name.keyed && name.key == "slug" && name.id == "obs::name",
          "a renamed binding keeps the route's key and takes the local name");
}

void test_use_params_with_location() {
    Lowered lowered(
        app(std::string(kParamsImport) + "\nimport { useLocation } from \"react-router-dom\";",
            "  const { oid } = useParams();\n  const { pathname } = useLocation();\n",
            "<Text>{oid + pathname}</Text>"));
    check(lowered.nav != nullptr && lowered.nav->observables.size() == 2,
          "useParams and useLocation coexist in one component");
}

void test_every_router_shim_shares_one_service_binding() {
    Lowered lowered(
        app("import { useNavigate, useLocation, useParams, NavLink } from \"react-router-dom\";",
            "  const navigate = useNavigate();\n  const { pathname } = useLocation();\n"
            "  const { oid } = useParams();\n",
            "<View onClick={() => navigate(\"/a\")}><Text>{pathname + oid}</Text>"
            "<NavLink to=\"/a\">A</NavLink></View>"));
    check(lowered.nav != nullptr && lowered.nav->services.size() == 1,
          "navigate, location, params and a NavLink are one RouterService requirement");
    check(lowered.nav != nullptr && lowered.nav->observables.size() == 3 &&
              !lowered.nav->handlers.empty(),
          "the reads and the handler still lower over the shared binding");
}

void test_rejected_params_forms() {
    expect_code("the whole params object",
                app(kParamsImport, "  const params = useParams();\n", "<View />"),
                "TESSERA_SHIM_FORM");
    expect_code("an argument", app(kParamsImport, "  const { oid } = useParams(1);\n", "<View />"),
                "TESSERA_SHIM_FORM");
    expect_code("a custom hook",
                std::string(kParamsImport) +
                    "\nfunction useP() {\n  const { oid } = useParams();\n  return { oid };\n}\n"
                    "export function Nav() { return <View />; }\n",
                "TESSERA_SHIM_FORM");
    const std::string tessera = "import { useService, useObservable } from \"tessera\";";
    expect_code(
        "a keyed observable read without its key",
        app(tessera,
            "  const r = useService<RouterService>();\n  const p = useObservable(r.param);\n",
            "<View />"),
        "TESSERA_REACT_HOOK_ARG");
    expect_code("a plain observable read with a key",
                app(tessera,
                    "  const r = useService<RouterService>();\n"
                    "  const p = useObservable(r.pathname(\"x\"));\n",
                    "<View />"),
                "TESSERA_REACT_HOOK_ARG");
    expect_code("a computed key",
                app(tessera,
                    "  const r = useService<RouterService>();\n"
                    "  const p = useObservable(r.param(id));\n",
                    "<View />"),
                "TESSERA_REACT_HOOK_ARG");
}

constexpr std::string_view kNestedImport =
    "import { Routes, Route, Outlet } from \"react-router-dom\";\n"
    "import { Children } from \"tessera\";\n";

// A layout that declares the slot, and a Nav whose root is `routes`.
std::string nested(std::string_view routes, std::string_view layout_body = "<Outlet />") {
    return std::string(kNestedImport) +
           "export type LayoutProps = { children: Children };\n"
           "export function Layout({ children }: LayoutProps) {\n  return "
           "<View><Text>Orders</Text>" +
           std::string(layout_body) +
           "</View>;\n}\n"
           "export function Nav() {\n  return " +
           std::string(routes) + ";\n}\n";
}

constexpr std::string_view kOrderRoutes = "<Routes><Route path=\"/\" element={<Text>Home</Text>} />"
                                          "<Route path=\"/orders\" element={<Layout />}>"
                                          "<Route index element={<Text>List</Text>} />"
                                          "<Route path=\":id\" element={<Text>Order</Text>} />"
                                          "</Route></Routes>";

void test_nested_routes_and_outlet_lower() {
    const Lowered lowered(nested(kOrderRoutes));
    check(lowered.nav != nullptr, "nested routes lower");
    if (lowered.nav == nullptr) {
        return;
    }
    check(first_observable(lowered) == "pattern" && lowered.nav->observables.size() == 1,
          "the whole tree is one read of the pattern observable");
    const ir::Component* layout = find_component(*lowered.result, "Layout");
    check(layout != nullptr && layout->root.children.size() == 2 &&
              layout->root.children[1].kind == ir::NodeKind::Slot,
          "<Outlet /> is the layout's children slot");
}

void test_a_pathless_layout_and_absolute_nested_paths() {
    const Lowered pathless(
        nested("<Routes><Route element={<Layout />}><Route path=\"/a\" element={<Text>A</Text>} />"
               "<Route path=\"/b\" element={<Text>B</Text>} /></Route></Routes>"));
    check(pathless.nav != nullptr, "a pathless layout over absolute child paths lowers");
    const Lowered absolute(
        nested("<Routes><Route path=\"/a\" element={<Layout />}>"
               "<Route path=\"/a/b\" element={<Text>B</Text>} /></Route></Routes>"));
    check(absolute.nav != nullptr, "an absolute child path under its parent lowers");
    const Lowered deep(nested(
        "<Routes><Route path=\"/a\" element={<Layout />}><Route path=\"b\" element={<Layout />}>"
        "<Route index element={<Text>I</Text>} /><Route path=\"c\" element={<Text>C</Text>} />"
        "</Route></Route></Routes>"));
    check(deep.nav != nullptr, "layouts nest two deep");
}

// react-router resolves a relative path against the parent route of `Routes`; at the top there is
// none, so it is the absolute path (#1136).
void test_a_relative_top_level_path() {
    const Lowered plain(
        nested("<Routes><Route path=\"orders\" element={<Text>O</Text>} /></Routes>"));
    check(plain.nav != nullptr, "a relative top-level path lowers");
    if (plain.nav != nullptr) {
        check(ir::to_text(ir::to_json(*plain.nav)).find("\"/orders\"") != std::string::npos,
              "it matches the pattern /orders");
    }
    const Lowered under_layout(
        nested("<Routes><Route element={<Layout />}><Route path=\"a\" element={<Text>A</Text>} />"
               "</Route></Routes>"));
    check(under_layout.nav != nullptr, "a relative path under a pathless top-level layout lowers");
    if (under_layout.nav != nullptr) {
        check(ir::to_text(ir::to_json(*under_layout.nav)).find("\"/a\"") != std::string::npos,
              "it matches the pattern /a");
    }
}

void test_rejected_nested_forms() {
    const auto routes = [](std::string_view inner) {
        return nested("<Routes>" + std::string(inner) + "</Routes>");
    };
    expect_code("a child outside its parent",
                routes("<Route path=\"/a\" element={<Layout />}><Route path=\"/b\" "
                       "element={<View />} /></Route>"),
                "TESSERA_SHIM_FORM");
    expect_code("a nested catch-all",
                routes("<Route path=\"/a\" element={<Layout />}><Route path=\"*\" "
                       "element={<View />} /></Route>"),
                "TESSERA_SHIM_FORM");
    expect_code("an index route at the top", routes("<Route index element={<View />} />"),
                "TESSERA_SHIM_FORM");
    expect_code("an index route with a path",
                routes("<Route path=\"/a\" element={<Layout />}><Route index path=\"x\" "
                       "element={<View />} /></Route>"),
                "TESSERA_SHIM_FORM");
    expect_code("an index route with children",
                routes("<Route path=\"/a\" element={<Layout />}><Route index element={<View />}>"
                       "<Route path=\"x\" element={<View />} /></Route></Route>"),
                "TESSERA_SHIM_FORM");
    expect_code("a layout element with its own children",
                routes("<Route path=\"/a\" element={<Layout><Text>x</Text></Layout>}>"
                       "<Route path=\"b\" element={<View />} /></Route>"),
                "TESSERA_SHIM_FORM");
    expect_code("a non-Route child of a Route",
                routes("<Route path=\"/a\" element={<Layout />}><View /></Route>"),
                "TESSERA_SHIM_FORM");
    expect_code("a Route with nothing to match", routes("<Route element={<View />} />"),
                "TESSERA_SHIM_FORM");
    expect_code("caseSensitive", routes("<Route path=\"/a\" caseSensitive element={<View />} />"),
                "TESSERA_SHIM_FORM");
    expect_code("an Outlet with a prop", nested(kOrderRoutes, "<Outlet context={id} />"),
                "TESSERA_SHIM_FORM");
    expect_code("an Outlet in a component with no children slot",
                std::string(kNestedImport) +
                    "export function Nav() {\n  return <View><Outlet /></View>;\n}\n",
                "TESSERA_SHIM_FORM");
    expect_code("an Outlet as the root",
                std::string(kNestedImport) +
                    "export type LayoutProps = { children: Children };\n"
                    "export function Nav({ children }: LayoutProps) {\n  return <Outlet />;\n}\n",
                "TESSERA_SHIM_FORM");
}

// Decision 11 (#1170): the layout's typed const is the provider value, the screen reads the context
// the type names.
std::string outlet_context_module(std::string_view layout_root, std::string_view screen_body) {
    return std::string(
               "import { Routes, Route, Outlet, useOutletContext } from \"react-router-dom\";\n"
               "import { Children } from \"tessera\";\n"
               "export type Row = { id: string; count: int };\n"
               "export type LayoutProps = { children: Children };\n"
               "export function Layout({ children }: LayoutProps) {\n"
               "  const ctx: Row = { id: \"a\", count: 2 };\n  return ") +
           std::string(layout_root) +
           ";\n}\n"
           "export function Screen() {\n" +
           std::string(screen_body) +
           "  return <Text>{row.id}</Text>;\n}\n"
           "export function Nav() {\n  return <Routes><Route path=\"/o\" element={<Layout />}>"
           "<Route index element={<Screen />} /></Route></Routes>;\n}\n";
}

void test_outlet_context_lowers_to_a_synthesized_context() {
    const Lowered lowered(outlet_context_module("<View><Outlet context={ctx} /></View>",
                                                "  const row = useOutletContext<Row>();\n"));
    check(lowered.nav != nullptr, "an outlet context lowers");
    if (lowered.nav == nullptr) {
        return;
    }
    const ir::Component* layout = find_component(*lowered.result, "Layout");
    const ir::Component* screen = find_component(*lowered.result, "Screen");
    check(layout != nullptr && layout->root.children.size() == 1 &&
              layout->root.children[0].provider == "OutletContext_Row" &&
              layout->root.children[0].children.size() == 1 &&
              layout->root.children[0].children[0].kind == ir::NodeKind::Slot,
          "<Outlet context> is the provider around the children slot");
    check(screen != nullptr && screen->environment.size() == 1 &&
              screen->environment[0].provider == "context:OutletContext_Row" &&
              screen->environment[0].type == "Row",
          "useOutletContext<Row> is the consumer of the synthesized context");
    const std::string json = ir::to_text(ir::to_json(*lowered.nav));
    check(!json.empty(), "the app root lowers beside it");
}

// #1187: a color is transparent, a length is 0 and an optional member is absent in the default.
void test_outlet_context_default_covers_color_length_and_optional() {
    const Lowered lowered(
        "import { Routes, Route, Outlet, useOutletContext } from \"react-router-dom\";\n"
        "import { Children } from \"tessera\";\n"
        "export type Row = { id: string; tint: color; gap: length; note?: string; badge?: int };\n"
        "export type LayoutProps = { children: Children };\n"
        "export function Layout({ children }: LayoutProps) {\n"
        "  const ctx: Row = { id: \"a\", tint: \"#ff0000\", gap: 4 };\n"
        "  return <View><Outlet context={ctx} /></View>;\n}\n"
        "export function Screen() {\n  const row = useOutletContext<Row>();\n"
        "  return <Text>{row.id}</Text>;\n}\n"
        "export function Nav() {\n  return <Routes><Route path=\"/o\" element={<Layout />}>"
        "<Route index element={<Screen />} /></Route></Routes>;\n}\n");
    check(lowered.nav != nullptr, "a color, a length and optional members have a default");
}

void test_rejected_outlet_context_forms() {
    const std::string read = "  const row = useOutletContext<Row>();\n";
    expect_code("a context value that is not a typed const of the layout",
                outlet_context_module("<View><Outlet context={children} /></View>", read),
                "TESSERA_SHIM_FORM");
    expect_code("a second prop on Outlet",
                outlet_context_module("<View><Outlet context={ctx} id=\"x\" /></View>", read),
                "TESSERA_SHIM_FORM");
    expect_code(
        "a destructured read",
        outlet_context_module("<View><Outlet context={ctx} /></View>",
                              "  const { id } = useOutletContext<Row>();\n  const row = { id };\n"),
        "TESSERA_SHIM_FORM");
    expect_code("a read without its type argument",
                outlet_context_module("<View><Outlet context={ctx} /></View>",
                                      "  const row = useOutletContext();\n"),
                "TESSERA_SHIM_FORM");
    expect_code("a context type with no zero value",
                std::string("import { useOutletContext } from \"react-router-dom\";\n"
                            "export type Row = { tint: list<int> };\n"
                            "export function Screen() {\n  const row = useOutletContext<Row>();\n"
                            "  return <Text>x</Text>;\n}\n"),
                "TESSERA_SHIM_FORM");
    expect_code("a context type neither declared nor imported",
                std::string("import { useOutletContext } from \"react-router-dom\";\n"
                            "export function Screen() {\n  const row = useOutletContext<Row>();\n"
                            "  return <Text>x</Text>;\n}\n"),
                "TESSERA_SHIM_FORM");
}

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
    const CrossFileLowered lowered(cross_file_declaring(),
                                   cross_file_reader("Row as R", "Row as R"));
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

// Issue #1162/#1181: each matching nested route is a bare conditional directly in the layout
// element's children (the layout's slot content), never wrapped in one View. A wrapper View
// would be a static child of the instance; what the shim emits instead is one conditional
// Component node per branch with `slot` empty (the children slot).
void test_nested_branches_are_bare_conditionals_in_the_slot() {
    const Lowered lowered(nested(kOrderRoutes));
    check(lowered.nav != nullptr, "nested routes lower for the bare-slot pin");
    if (lowered.nav == nullptr || !lowered.result) {
        return;
    }
    const ir::Component* nav = lowered.nav;
    bool saw_layout_branch = false;
    const std::function<void(const ir::Node&)> walk = [&](const ir::Node& node) {
        if (node.kind == ir::NodeKind::Component && node.component == "comp::Layout") {
            check(!node.children.empty(),
                  "the layout instance carries its matching routes as slot content");
            for (const ir::Node& child : node.children) {
                check(child.condition != nullptr,
                      "each matching branch is a conditional directly in the slot");
                check(child.slot.empty(), "the branch fills the children slot");
                check(child.kind == ir::NodeKind::Component || child.kind == ir::NodeKind::Text ||
                          child.kind == ir::NodeKind::View,
                      "the branch is the route element itself, not wrapped in a View");
                saw_layout_branch = true;
            }
        }
        for (const ir::Node& child : node.children) {
            walk(child);
        }
    };
    walk(nav->root);
    check(saw_layout_branch, "the layout's nested routes appear as bare slot branches");
}

void test_use_outlet_is_the_children_slot() {
    const std::string layout =
        "import { Routes, Route, useOutlet } from \"react-router-dom\";\n"
        "import { Children } from \"tessera\";\n"
        "export type LayoutProps = { children: Children };\n"
        "export function Layout({ children }: LayoutProps) {\n"
        "  const outlet = useOutlet();\n  return <View><Text>Orders</Text>{outlet}</View>;\n}\n";
    const Lowered lowered(layout +
                          "export function Nav() {\n  return <Routes><Route path=\"/orders\" "
                          "element={<Layout />}><Route index element={<Text>List</Text>} />"
                          "</Route></Routes>;\n}\n");
    check(lowered.nav != nullptr, "a layout with useOutlet lowers");
    const ir::Component* found =
        lowered.result ? find_component(*lowered.result, "Layout") : nullptr;
    check(found != nullptr && found->root.children.size() == 2 &&
              found->root.children[1].kind == ir::NodeKind::Slot,
          "{outlet} is the layout's children slot");
}

void test_rejected_use_outlet_forms() {
    const std::string imports = "import { useOutlet } from \"react-router-dom\";\n"
                                "import { Children } from \"tessera\";\n"
                                "export type LayoutProps = { children: Children };\n";
    expect_code(
        "useOutlet in a component with no children slot",
        imports +
            "export function Nav() {\n  const o = useOutlet();\n  return <View>{o}</View>;\n}\n",
        "TESSERA_SHIM_FORM");
    expect_code("useOutlet destructured",
                imports +
                    "export function Nav({ children }: LayoutProps) {\n  const [o] = useOutlet();\n"
                    "  return <View>{o}</View>;\n}\n",
                "TESSERA_SHIM_FORM");
    expect_code("useOutlet with an argument",
                imports +
                    "export function Nav({ children }: LayoutProps) {\n  const o = useOutlet(1);\n"
                    "  return <View>{o}</View>;\n}\n",
                "TESSERA_SHIM_FORM");
}

int main() {
    test_use_outlet_is_the_children_slot();
    test_rejected_use_outlet_forms();
    test_outlet_context_lowers_to_a_synthesized_context();
    test_outlet_context_default_covers_color_length_and_optional();
    test_rejected_outlet_context_forms();
    test_cross_file_outlet_context_lowers();
    test_cross_file_outlet_context_converges_on_canonical_name();
    test_rejected_cross_file_outlet_context_forms();
    test_outlet_import_cycle_terminates();
    test_use_params_reads_a_keyed_observable_per_name();
    test_use_params_with_location();
    test_every_router_shim_shares_one_service_binding();
    test_rejected_params_forms();
    test_nested_routes_and_outlet_lower();
    test_a_pathless_layout_and_absolute_nested_paths();
    test_a_relative_top_level_path();
    test_rejected_nested_forms();
    test_nested_branches_are_bare_conditionals_in_the_slot();
    return finish("shim_router_nested");
}

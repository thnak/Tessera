// SPDX-License-Identifier: MIT

// ADR-121 (#1563): a `lazy` component used as a route element is a commitment to build it on its
// first show (ADR-087 slice 6). Routes lower to `tesseraRoutePattern === "/p" && <X />`, so the
// route element is an ordinary conditional branch: an eligible instance gets the lazy branch and
// (`mount="idle"`) the idle hook, including a leaf written directly in a layout's slot content
// (ADR-121 decision 5), while one that cannot build late (a layout with slot children) is
// TESSERA_LAZY_INELIGIBLE with its reason instead of a silent eager build. `mount="eager"` opts
// out; without `lazy` the ADR-087 rule stays silent and eager.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

constexpr std::string_view kHome =
    "export function Home() { return <View><Text>home</Text></View>; }\n";
constexpr std::string_view kOrders =
    "export function Orders() { return <View><Text>orders</Text></View>; }\n";
constexpr std::string_view kLeaf =
    "export function Leaf() { return <View><Text>leaf</Text></View>; }\n";
constexpr std::string_view kLayout = "import { Outlet } from \"react-router-dom\";\n"
                                     "import { Children } from \"tessera\";\n"
                                     "export type LayoutProps = { children: Children };\n"
                                     "export function Layout({ children }: LayoutProps) {\n"
                                     "  return <View><Text>layout</Text><Outlet /></View>;\n"
                                     "}\n";

constexpr std::string_view kRoutesImport = "import { Routes, Route } from \"react-router-dom\";\n"
                                           "import { lazy } from \"react\";\n";

struct LoweredRoutes {
    std::optional<ir::IrModule> module;
};

ir::IrModule into_module(lowering::LoweredModule&& lowered) {
    ir::IrModule module;
    module.name = std::move(lowered.name);
    module.components = std::move(lowered.components);
    module.bindings = std::move(lowered.bindings);
    module.stylesheets = std::move(lowered.stylesheets);
    module.types = std::move(lowered.types);
    return module;
}

// Lowers Nav.tsx (`nav_source`) with the component files it imports. The shim pass has already
// run on Nav; lowering resolves the route rewrite and the `lazy` bindings to IR component refs.
std::optional<ir::IrModule> lower_nav(std::string nav_source, bool with_leaf, bool with_layout) {
    Project project;
    project.add(parse_file("ui/Home.tsx", std::string(kHome)));
    project.add(parse_file("ui/Orders.tsx", std::string(kOrders)));
    if (with_leaf) {
        project.add(parse_file("ui/Leaf.tsx", std::string(kLeaf)));
    }
    if (with_layout) {
        project.add(parse_file_expanded("ui/Layout.tsx", std::string(kLayout)));
    }
    project.add(parse_file_expanded("ui/Nav.tsx", std::move(nav_source)));
    auto result = project.lower("nav");
    check(result.has_value(), "the route project lowers: " + first_message(result));
    if (!result) {
        return std::nullopt;
    }
    ir::IrModule module = into_module(std::move(*result));
    check(ids::assign_identity(module, "route-lazy-test").has_value(), "identity assigns");
    check(ir::validate(module).empty(), "the lowered route module validates");
    return module;
}

const ir::Component* find_nav(const ir::IrModule& module) {
    for (const ir::Component& component : module.components) {
        if (component.name == "Nav") {
            return &component;
        }
    }
    return nullptr;
}

void collect_conditionals(const ir::Node& node, std::vector<const ir::Node*>& out) {
    if (node.kind == ir::NodeKind::Component && node.condition != nullptr) {
        out.push_back(&node);
    }
    for (const ir::Node& child : node.children) {
        collect_conditionals(child, out);
    }
    if (node.fallback) {
        collect_conditionals(*node.fallback, out);
    }
    if (node.item_template) {
        collect_conditionals(*node.item_template, out);
    }
}

const ir::Node* route_branch(const ir::Component& nav, std::string_view component) {
    std::vector<const ir::Node*> branches;
    collect_conditionals(nav.root, branches);
    for (const ir::Node* branch : branches) {
        if (branch->component == component) {
            return branch;
        }
    }
    return nullptr;
}

codegen::CodegenResult generate(const ir::IrModule& module) {
    return codegen::generate(module, {}, std::nullopt);
}

std::string file_text(const codegen::CodegenResult& result, std::string_view path) {
    if (!result) {
        return {};
    }
    for (const codegen::GeneratedFile& file : *result) {
        if (file.path == path) {
            return file.text;
        }
    }
    return {};
}

// Eligible lazy route elements are conditional branches built on first show; `mount="idle"` also
// adds the owner's idle hook, so the next route can be pre-built while the scene is quiet.
void test_lazy_route_elements_build_on_first_show_and_idle() {
    const std::string nav = std::string(kRoutesImport) +
                            "const Home = lazy(() => import(\"./Home\"));\n"
                            "const Orders = lazy(() => import(\"./Orders\"));\n"
                            "export function Nav() {\n"
                            "  return <Routes>\n"
                            "    <Route path=\"/\" element={<Home />} />\n"
                            "    <Route path=\"/orders\" element={<Orders mount=\"idle\" />} />\n"
                            "  </Routes>;\n"
                            "}\n";
    const auto module = lower_nav(nav, false, false);
    if (!module) {
        return;
    }
    const ir::Component* nav_component = find_nav(*module);
    check(nav_component != nullptr, "Nav is lowered");
    if (nav_component == nullptr) {
        return;
    }
    const ir::Node* home = route_branch(*nav_component, "comp::Home");
    const ir::Node* orders = route_branch(*nav_component, "comp::Orders");
    check(home != nullptr && home->lazy && home->mount.empty(),
          "the lazy Home route element is a lazy conditional branch built on first show");
    check(orders != nullptr && orders->lazy && orders->mount == "idle",
          "mount=idle on the lazy Orders route element is kept as the pre-init hint");
    const auto generated = generate(*module);
    check(generated.has_value(), "the lazy route module generates: " +
                                     (generated ? std::string() : generated.error().front()));
    if (!generated) {
        return;
    }
    const std::string base = file_text(generated, "Nav.g.hpp");
    check(
        contains(base, "void build_branch_") && contains(base, "bool idle_build();") &&
            contains(base, "update_ticket_.idle = [](void* context) {"),
        "the lazy routes are built by their branch builders and the idle route has the idle hook");
    check(contains(base, "if (!branch_") && contains(base, "built_) { build_branch_"),
          "apply_children builds an unbuilt lazy route on its first show");
}

// `mount="eager"` is the author's explicit opt-out, even on a `lazy` binding.
void test_mount_eager_opts_out_of_lazy_route() {
    const std::string nav =
        std::string(kRoutesImport) +
        "const Home = lazy(() => import(\"./Home\"));\n"
        "export function Nav() {\n"
        "  return <Routes><Route path=\"/\" element={<Home mount=\"eager\" />} />"
        "</Routes>;\n"
        "}\n";
    const auto module = lower_nav(nav, false, false);
    if (!module) {
        return;
    }
    const ir::Component* nav_component = find_nav(*module);
    const ir::Node* home =
        nav_component != nullptr ? route_branch(*nav_component, "comp::Home") : nullptr;
    check(home != nullptr && home->lazy && home->mount == "eager",
          "mount=eager is kept on the lazy route element");
    const auto generated = generate(*module);
    check(generated.has_value(), "mount=eager on a lazy route generates: " +
                                     (generated ? std::string() : generated.error().front()));
    if (!generated) {
        return;
    }
    check(!contains(file_text(generated, "Nav.g.hpp"), "void build_branch_"),
          "the eager route is built with its owner, not by a late branch builder");
}

// A lazy layout route has slot children (the nested route branches), which the owner builds with
// its own tree: the commitment is broken and codegen names the reason.
void test_lazy_layout_route_is_ineligible_with_reason() {
    const std::string nav = std::string(kRoutesImport) +
                            "const Layout = lazy(() => import(\"./Layout\"));\n"
                            "export function Nav() {\n"
                            "  return <Routes>\n"
                            "    <Route path=\"/a\" element={<Layout />}>\n"
                            "      <Route index element={<Text>i</Text>} />\n"
                            "    </Route>\n"
                            "  </Routes>;\n"
                            "}\n";
    const auto module = lower_nav(nav, false, true);
    if (!module) {
        return;
    }
    const auto generated = generate(*module);
    check(!generated.has_value(), "a lazy layout route is rejected");
    if (!generated.has_value()) {
        const std::string& message = generated.error().front();
        check(contains(message, "TESSERA_LAZY_INELIGIBLE") && contains(message, "slot children") &&
                  contains(message, "comp::Layout"),
              "the diagnostic names the code, the instance's component and slot children");
    }
}

// A leaf route written directly in a layout's `{children}` slot is a slot-host conditional branch
// of the route component: it is built on its first show like any eligible route element (ADR-121
// decision 5), and `mount="idle"` pre-builds it from the owner's idle hook. The layout instance
// itself stays eager above it; the leaf's host attaches inside the callee's Slot parent.
void test_lazy_leaf_in_layout_slot_content_builds_on_first_show() {
    const std::string nav = std::string(kRoutesImport) +
                            "import { Layout } from \"./Layout\";\n"
                            "const Leaf = lazy(() => import(\"./Leaf\"));\n"
                            "export function Nav() {\n"
                            "  return <Routes>\n"
                            "    <Route path=\"/a\" element={<Layout />}>\n"
                            "      <Route index element={<Leaf mount=\"idle\" />} />\n"
                            "    </Route>\n"
                            "  </Routes>;\n"
                            "}\n";
    const auto module = lower_nav(nav, true, true);
    if (!module) {
        return;
    }
    const ir::Component* nav_component = find_nav(*module);
    const ir::Node* leaf =
        nav_component != nullptr ? route_branch(*nav_component, "comp::Leaf") : nullptr;
    check(leaf != nullptr && leaf->lazy && leaf->mount == "idle",
          "the lazy leaf route in the layout's slot content is a lazy conditional branch");
    const auto generated = generate(*module);
    check(generated.has_value(), "a lazy leaf in slot content generates: " +
                                     (generated ? std::string() : generated.error().front()));
    if (!generated) {
        return;
    }
    const std::string base = file_text(generated, "Nav.g.hpp");
    check(contains(base, "void build_branch_") && contains(base, "bool idle_build();") &&
              contains(base, "if (!branch_") && contains(base, "built_) { build_branch_"),
          "the slot-host lazy leaf has a branch builder, the first-show guard and the idle hook");
    check(contains(file_text(generated, "Layout.g.hpp"), "slot_parent() const"),
          "the layout exposes its Slot parent for the caller's slot-content branch walk");
}

// Without `lazy`, the same ineligible shapes are built eagerly and silently (ADR-087's rule).
void test_non_lazy_ineligible_route_stays_eager_and_silent() {
    const std::string nav = "import { Routes, Route } from \"react-router-dom\";\n"
                            "import { Layout } from \"./Layout\";\n"
                            "export function Nav() {\n"
                            "  return <Routes>\n"
                            "    <Route path=\"/a\" element={<Layout />}>\n"
                            "      <Route index element={<Text>i</Text>} />\n"
                            "    </Route>\n"
                            "  </Routes>;\n"
                            "}\n";
    const auto module = lower_nav(nav, false, true);
    if (!module) {
        return;
    }
    const auto generated = generate(*module);
    check(generated.has_value(), "a plain ineligible layout route stays silent: " +
                                     (generated ? std::string() : generated.error().front()));
    if (!generated) {
        return;
    }
    check(!contains(file_text(generated, "Nav.g.hpp"), "void build_branch_"),
          "the plain layout route is built eagerly with its owner");
}

} // namespace

int main() {
    test_lazy_route_elements_build_on_first_show_and_idle();
    test_mount_eager_opts_out_of_lazy_route();
    test_lazy_layout_route_is_ineligible_with_reason();
    test_lazy_leaf_in_layout_slot_content_builds_on_first_show();
    test_non_lazy_ineligible_route_stays_eager_and_silent();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "shim router lazy route tests passed\n";
    return 0;
}

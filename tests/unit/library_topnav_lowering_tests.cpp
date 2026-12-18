// SPDX-License-Identifier: MIT

// `packages/tessera-ui/TopNav.tsx` (issue #1654, docs/specs/components/TopNav.md) lowers, gets
// identity under a salt, validates and generates C++: the data-driven overflow path renders the
// leading items inline and the rest in its own More `Menu`, measured by `useOverflow`, while the
// legacy `children` form stays untouched. A demo page drives the generated bases through the
// runtime test (library_topnav_runtime).
//
// The goldens (`--write` regenerates them) are the ADR-040 bases the runtime test compiles; they
// come from the library TSX and the demo below, never by hand.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef TESSERA_CODEGEN_GOLDEN_DIR
#error "TESSERA_CODEGEN_GOLDEN_DIR must be defined by the build"
#endif
#ifndef TESSERA_UI_PACKAGE_DIR
#error "TESSERA_UI_PACKAGE_DIR must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

bool write_goldens = false;

std::string read_ui(const char* file) {
    std::ifstream in(std::string(TESSERA_UI_PACKAGE_DIR) + "/" + file, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    check(!text.empty(), std::string(file) + " is readable");
    return text;
}

codegen::CodegenResult generate(const ir::IrModule& module) {
    return codegen::generate(module, {}, std::nullopt);
}

void finish_module(lowering::LoweredModule& lowered, const char* salt, bool goldens = true) {
    ir::IrModule module;
    module.name = lowered.name;
    module.components = std::move(lowered.components);
    module.bindings = std::move(lowered.bindings);
    check(ids::assign_identity(module, salt).has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    const auto generated = generate(module);
    check(generated.has_value(),
          "the module generates C++: " + (generated                   ? std::string()
                                          : generated.error().empty() ? std::string()
                                                                      : generated.error().front()));
    if (!generated || !goldens) {
        return;
    }
    for (const codegen::GeneratedFile& file : *generated) {
        const std::filesystem::path path =
            std::filesystem::path(TESSERA_CODEGEN_GOLDEN_DIR) / "topnav" / file.path;
        if (write_goldens) {
            std::filesystem::create_directories(path.parent_path());
            std::ofstream out(path, std::ios::binary);
            out << file.text;
            continue;
        }
        std::ifstream golden(path, std::ios::binary);
        std::ostringstream text;
        text << golden.rdbuf();
        check(text.str() == file.text, "the golden topnav/" + file.path + " is current");
    }
}

const ir::Node* find_component_node(const ir::Node& node, const char* component) {
    if (node.kind == ir::NodeKind::Component && node.component == component) {
        return &node;
    }
    for (const ir::Node& child : node.children) {
        if (const ir::Node* found = find_component_node(child, component)) {
            return found;
        }
    }
    return nullptr;
}

bool has_slot(const ir::Node& node) {
    if (node.kind == ir::NodeKind::Slot) {
        return true;
    }
    for (const ir::Node& child : node.children) {
        if (has_slot(child)) {
            return true;
        }
    }
    return false;
}

// The page the runtime test drives: the data-driven overflow bar (four destinations, selections
// counted) and the legacy children bar beside it.
constexpr const char* kDemo =
    "import { useState } from \"tessera\";\n"
    "import { TopNav } from \"./TopNav\";\n"
    "import { TopNavItem } from \"./TopNavItem\";\n"
    "export function TopNavDemo() {\n"
    "  const [picked, setPicked] = useState<int>(0);\n"
    "  const [tab, setTab] = useState<int>(1);\n"
    "  return (\n"
    "    <View>\n"
    "      <TopNav label=\"Primary\" productName=\"Tessera\"\n"
    "              items={[\"Home\", \"Docs\", \"Pricing\", \"Blog\"]}\n"
    "              selectedItem={tab} onSelect={(i: int) => { setPicked(i); setTab(i); }} />\n"
    "      <TopNav label=\"Legacy\">\n"
    "        <TopNavItem label=\"Home\" onSelect={() => setPicked(1)} />\n"
    "      </TopNav>\n"
    "      <Text>{picked}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

void add_library(Project& project) {
    for (const char* file :
         {"TopNav.tsx", "TopNavItem.tsx", "TopNavFlex.tsx", "Menu.tsx", "MenuItem.tsx",
          "MenuGroup.tsx", "MenuSeparator.tsx", "Icon.tsx", "icons/IconGlyph.tsx"}) {
        project.add(parse_file("ui/" + std::string(file), read_ui(file)));
    }
}

} // namespace

int main(int argc, char** argv) {
    write_goldens = argc > 1 && std::string_view(argv[1]) == "--write";
    Project project;
    add_library(project);
    auto result = project.lower("topnav_library");
    check(result.has_value(), "the library project lowers: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library topnav lowering");
    }
    const ir::Component* nav = find_component(*result, "TopNav");
    check(nav != nullptr, "the TopNav component exists");
    if (nav != nullptr) {
        std::string props;
        for (const ir::Prop& prop : nav->props) {
            props += prop.name + ":" + prop.type + (prop.default_value ? "=" : "") + " ";
        }
        check(props == "label:string productName:string= productIcon:string= onProduct:callback "
                       "items:list<string>= selectedItem:int= moreLabel:string= moreReserved:int= "
                       "moreGap:int= onSelect:callback<int> children:children ",
              "the declared props: " + props);
        // The overflow measurement is the component's own behavior hook over the items row.
        check(nav->behaviors.size() == 1 && nav->behaviors.front().hook == "useOverflow" &&
                  nav->behaviors.front().behavior == "overflow",
              "the TopNav owns the useOverflow behavior");
        // The More menu is the library Menu holding MenuItems, and the legacy slot survives.
        check(find_component_node(nav->root, "comp::Menu") != nullptr,
              "the overflow path composes the library Menu");
        check(find_component_node(nav->root, "comp::MenuItem") != nullptr,
              "the overflow entries are MenuItems");
        check(find_component_node(nav->root, "comp::TopNavItem") != nullptr,
              "the inline entries are TopNavItems");
        check(has_slot(nav->root), "the legacy children slot survives");
    }
    // The library module alone only proves it lowers and validates; its goldens would collide
    // with the demo project's (same component names, different namespace), so only the demo
    // project's bases are committed (the ADR-040 path the runtime test compiles).
    finish_module(*result, "topnav-library", false);

    // The demo project: the runtime test compiles these bases.
    Project demo_project;
    add_library(demo_project);
    demo_project.add(parse_file("ui/TopNavDemo.tsx", kDemo));
    auto demo = demo_project.lower("topnav_demo");
    check(demo.has_value(), "the demo project lowers: " + first_message(demo));
    if (demo) {
        finish_module(*demo, "topnav-demo");
    }
    return jsx_test::finish("library topnav lowering");
}

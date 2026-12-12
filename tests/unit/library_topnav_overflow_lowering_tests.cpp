// SPDX-License-Identifier: MIT

// `packages/tessera-ui/TopNavOverflow.tsx` (issue #1654): the caller-composed automatic More
// menu. The composition lowers as a project with the Menu and TopNav families it composes, the
// generated base proves the `useOverflow` behavior wiring and the TopNav/Menu composition, and
// the demo page instantiates it. `--write` owns the committed goldens (the Button pattern).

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

std::string read(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void add_file(Project& project, const char* file) {
    const std::string dir = std::string(TESSERA_UI_PACKAGE_DIR) + "/";
    project.add(parse_file(std::string("packages/tessera-ui/") + file, read(dir + file)));
}

const ir::Component* component(const std::vector<ir::Component>& components,
                               std::string_view name) {
    for (const ir::Component& c : components) {
        if (c.name == name) {
            return &c;
        }
    }
    return nullptr;
}

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

void check_goldens(const std::vector<codegen::GeneratedFile>& files) {
    for (const codegen::GeneratedFile& file : files) {
        const std::filesystem::path path =
            std::filesystem::path(TESSERA_CODEGEN_GOLDEN_DIR) / "topnav_overflow" / file.path;
        if (write_goldens) {
            std::filesystem::create_directories(path.parent_path());
            std::ofstream out(path, std::ios::binary);
            out << file.text;
            continue;
        }
        std::ifstream golden(path, std::ios::binary);
        std::ostringstream text;
        text << golden.rdbuf();
        check(text.str() == file.text, "the golden " + file.path + " is current");
    }
}

constexpr const char* kDemo =
    "import { useState } from \"tessera\";\n"
    "import { TopNavOverflow } from \"./TopNavOverflow\";\n"
    "export function TopNavDemo() {\n"
    "  const [picks, setPicks] = useState<int>(0);\n"
    ""
    "  return (\n"
    "    <TopNavOverflow label=\"Primary\"\n"
    "      itemLabels={[\"Home\", \"Products\", \"Pricing\", \"Docs\", \"Blog\"]}\n"
    "      itemValues={[\"home\", \"products\", \"pricing\", \"docs\", \"blog\"]}\n"
    "      itemDisabled={[false, false, false, false, false]}\n"
    "      onSelect={() => setPicks(picks + 1)} />\n"
    "  );\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    write_goldens = argc > 1 && std::string_view(argv[1]) == "--write";
    Project project;
    for (const char* file :
         {"TopNavOverflow.tsx", "TopNav.tsx", "TopNavItem.tsx", "TopNavFlex.tsx", "Menu.tsx",
          "MenuItem.tsx", "MenuGroup.tsx", "MenuSeparator.tsx", "Icon.tsx"}) {
        add_file(project, file);
    }
    // Icon.tsx imports its glyph set from icons/IconGlyph (the icon lowering pattern).
    {
        const std::string glyph =
            read(std::string(TESSERA_UI_PACKAGE_DIR) + "/icons/IconGlyph.tsx");
        project.add(parse_file("packages/tessera-ui/icons/IconGlyph.tsx", glyph));
    }
    project.add(parse_file("packages/tessera-ui/TopNavDemo.tsx", kDemo));
    auto result = project.lower("topnav_overflow_demo");
    check(result.has_value(), "the demo project lowers: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library topnav overflow lowering");
    }
    const ir::Component* overflow = component(result->components, "TopNavOverflow");
    check(overflow != nullptr, "the TopNavOverflow component exists");
    const ir::Component* demo = component(result->components, "TopNavDemo");
    check(demo != nullptr, "the TopNavDemo component exists");
    check(!overflow->behaviors.empty(), "the composition owns the useOverflow behavior");
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "topnav-overflow-demo").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the demo module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    const auto generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(), "the demo generates C++");
    if (generated) {
        std::string all;
        for (const codegen::GeneratedFile& file : *generated) {
            all += file.text;
        }
        check(contains(all, "overflow"), "the overflow behavior is named in the generated base");
        check(contains(all, "TopNavOverflow"), "the composition generates");
        check_goldens(*generated);
    }
    const std::string css = read(std::string(TESSERA_UI_PACKAGE_DIR) + "/top-nav-overflow.css");
    check(css.find(".ttno-items") != std::string::npos &&
              css.find(".ttno-more") != std::string::npos,
          "top-nav-overflow.css styles its parts");
    return jsx_test::finish("library topnav overflow lowering");
}

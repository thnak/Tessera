// SPDX-License-Identifier: MIT
//
// `packages/tessera-ui/ScrollSpy.tsx` (issue #1653) together with a demo page, under TestApp
// goldens: the demo wraps three sections in a `ScrollSpy`, so the runtime test can drive a
// real `Scroll` offset through `onScroll` and check the active `OutlineItem`s, and click an
// item to check the `scrollTo` path. `--write` regenerates the committed goldens (the Button
// pattern).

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
#ifndef TESSERA_SCROLLSPY_TSX
#error "TESSERA_SCROLLSPY_TSX must be defined by the build"
#endif
#ifndef TESSERA_OUTLINE_TSX
#error "TESSERA_OUTLINE_TSX must be defined by the build"
#endif
#ifndef TESSERA_OUTLINEITEM_TSX
#error "TESSERA_OUTLINEITEM_TSX must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

bool write_goldens = false;

const ir::Component* find_component(const std::vector<ir::Component>& components,
                                    std::string_view name) {
    for (const ir::Component& component : components) {
        if (component.name == name) {
            return &component;
        }
    }
    return nullptr;
}

// Ten sections: the list loop over `sectionIds` is not capped (the earlier composition mapped a
// fixed 0..7 index list), so the demo pins a count past eight.
constexpr const char* kDemo =
    "import { ScrollSpy } from \"./ScrollSpy\";\n"
    "export function ScrollSpyDemo() {\n"
    "  return (\n"
    "    <ScrollSpy label=\"On this page\"\n"
    "      sectionIds={[\"s0\", \"s1\", \"s2\", \"s3\", \"s4\", \"s5\", \"s6\", \"s7\", \"s8\", "
    "\"s9\"]}\n"
    "      sectionLabels={[\"S0\", \"S1\", \"S2\", \"S3\", \"S4\", \"S5\", \"S6\", \"S7\", \"S8\", "
    "\"S9\"]}\n"
    "      sectionTops={[0, 100, 200, 300, 400, 500, 600, 700, 800, 900]}>\n"
    "      <Text>S0 body</Text>\n"
    "      <Text>S1 body</Text>\n"
    "      <Text>S2 body</Text>\n"
    "      <Text>S3 body</Text>\n"
    "      <Text>S4 body</Text>\n"
    "      <Text>S5 body</Text>\n"
    "      <Text>S6 body</Text>\n"
    "      <Text>S7 body</Text>\n"
    "      <Text>S8 body</Text>\n"
    "      <Text>S9 body</Text>\n"
    "    </ScrollSpy>\n"
    "  );\n"
    "}\n";

void check_goldens(const std::vector<codegen::GeneratedFile>& files) {
    for (const codegen::GeneratedFile& file : files) {
        const std::filesystem::path path =
            std::filesystem::path(TESSERA_CODEGEN_GOLDEN_DIR) / "scrollspy" / file.path;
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

std::string read_file(const char* path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

} // namespace

int main(int argc, char** argv) {
    write_goldens = argc > 1 && std::string_view(argv[1]) == "--write";
    const std::string spy = read_file(TESSERA_SCROLLSPY_TSX);
    const std::string outline = read_file(TESSERA_OUTLINE_TSX);
    const std::string outline_item = read_file(TESSERA_OUTLINEITEM_TSX);
    check(!spy.empty(), "ScrollSpy.tsx is readable");
    check(!outline.empty(), "Outline.tsx is readable");
    check(!outline_item.empty(), "OutlineItem.tsx is readable");
    Project project;
    project.add(parse_file("ui/ScrollSpy.tsx", spy));
    project.add(parse_file("ui/Outline.tsx", outline));
    project.add(parse_file("ui/OutlineItem.tsx", outline_item));
    project.add(parse_file("ui/ScrollSpyDemo.tsx", kDemo));
    auto result = project.lower("scrollspy_demo");
    check(result.has_value(), "the demo project lowers: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library scrollspy lowering");
    }
    const ir::Component* component = find_component(result->components, "ScrollSpy");
    check(component != nullptr, "the ScrollSpy component exists");
    const ir::Component* demo = find_component(result->components, "ScrollSpyDemo");
    check(demo != nullptr, "the demo component exists");
    if (component != nullptr) {
        bool fixed_rows = false;
        for (const ir::State& cell : component->state) {
            fixed_rows = fixed_rows || cell.name == "rows";
        }
        check(!fixed_rows, "the fixed 0..7 rows state is gone");
    }
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "scrollspy-demo").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the demo module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    const auto generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(), "the demo generates C++");
    if (generated) {
        check_goldens(*generated);
    }
    return jsx_test::finish("library scrollspy lowering");
}

// SPDX-License-Identifier: MIT
//
// `packages/tessera-ui/Carousel.tsx` (issue #1617, docs/specs/components/Carousel.md) together
// with `PageControl` and a demo page: the rail lowers `useElementSize` (the viewport width before
// the first scroll), the ref's `scrollBy`/`scrollTo` for paging and optional `pageCount` page dots.
// `--write` regenerates the committed goldens under tests/golden/codegen/carousel, which the
// runtime test compiles.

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
#ifndef TESSERA_CAROUSEL_TSX
#error "TESSERA_CAROUSEL_TSX must be defined by the build"
#endif
#ifndef TESSERA_PAGECONTROL_TSX
#error "TESSERA_PAGECONTROL_TSX must be defined by the build"
#endif
#ifndef TESSERA_PAGECONTROLDOT_TSX
#error "TESSERA_PAGECONTROLDOT_TSX must be defined by the build"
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

constexpr const char* kDemo = "import { Carousel } from \"./Carousel\";\n"
                              "export function CarouselDemo() {\n"
                              "  return (\n"
                              "    <Carousel label=\"Gallery\" pageCount={3}>\n"
                              "      <Text>One</Text>\n"
                              "      <Text>Two</Text>\n"
                              "      <Text>Three</Text>\n"
                              "      <Text>Four</Text>\n"
                              "    </Carousel>\n"
                              "  );\n"
                              "}\n";

void check_goldens(const std::vector<codegen::GeneratedFile>& files) {
    for (const codegen::GeneratedFile& file : files) {
        const std::filesystem::path path =
            std::filesystem::path(TESSERA_CODEGEN_GOLDEN_DIR) / "carousel" / file.path;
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
    const std::string carousel = read_file(TESSERA_CAROUSEL_TSX);
    const std::string page_control = read_file(TESSERA_PAGECONTROL_TSX);
    const std::string dot = read_file(TESSERA_PAGECONTROLDOT_TSX);
    check(!carousel.empty(), "Carousel.tsx is readable");
    check(!page_control.empty(), "PageControl.tsx is readable");
    check(!dot.empty(), "PageControlDot.tsx is readable");
    Project project;
    project.add(parse_file("ui/Carousel.tsx", carousel));
    project.add(parse_file("ui/PageControl.tsx", page_control));
    project.add(parse_file("ui/PageControlDot.tsx", dot));
    project.add(parse_file("ui/CarouselDemo.tsx", kDemo));
    auto result = project.lower("carousel_demo");
    check(result.has_value(), "the demo project lowers: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library carousel lowering");
    }
    const ir::Component* component = find_component(result->components, "Carousel");
    check(component != nullptr, "the Carousel component exists");
    const ir::Component* demo = find_component(result->components, "CarouselDemo");
    check(demo != nullptr, "the demo component exists");
    if (component != nullptr) {
        std::string props;
        for (const ir::Prop& prop : component->props) {
            props += prop.name + ":" + prop.type + (prop.default_value ? "=" : "") + " ";
        }
        check(props == "label:string pageCount:int= children:children ",
              "the declared props include the optional pageCount: " + props);
        bool size_hook = false;
        for (const ir::Behavior& behavior : component->behaviors) {
            size_hook = size_hook || behavior.behavior == "element_size";
        }
        check(size_hook, "Carousel reads the viewport width through useElementSize");
    }
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "carousel-demo").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the demo module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    const auto generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(), "the demo generates C++");
    if (generated) {
        check_goldens(*generated);
    }
    return jsx_test::finish("library carousel lowering");
}

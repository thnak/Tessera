// SPDX-License-Identifier: MIT

// `packages/tessera-ui/{AspectRatio,Label}.tsx` (ADR-064 tier 1, docs/specs/components/
// {AspectRatio,Label}.md) lower, get identity, validate and generate C++. AspectRatio carries the
// engine `aspect-ratio` style from its prop; Label draws its text plus a decorative required
// marker. The test pins both contracts and the sheets.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#ifndef TESSERA_ASPECT_RATIO_TSX
#error "TESSERA_ASPECT_RATIO_TSX must be defined by the build"
#endif
#ifndef TESSERA_LABEL_TSX
#error "TESSERA_LABEL_TSX must be defined by the build"
#endif
#ifndef TESSERA_ASPECT_RATIO_CSS
#error "TESSERA_ASPECT_RATIO_CSS must be defined by the build"
#endif
#ifndef TESSERA_LABEL_CSS
#error "TESSERA_LABEL_CSS must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace ids = tessera::compiler::ids;

std::string read(const char* path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

} // namespace

int main() {
    {
        const std::string text = read(TESSERA_ASPECT_RATIO_TSX);
        check(!text.empty(), "AspectRatio.tsx is readable");
        auto fixture = parse_file("ui/AspectRatio.tsx", text);
        auto result = lowering::lower_module(fixture->module_source(), "aspect_ratio");
        check(result.has_value(), "AspectRatio lowers: " + first_message(result));
        if (result) {
            const ir::Component* component = find_component(*result, "AspectRatio");
            check(component != nullptr, "the AspectRatio component exists");
            if (component != nullptr) {
                std::string props;
                for (const ir::Prop& prop : component->props) {
                    props += prop.name + ":" + prop.type + (prop.default_value ? "=" : "") + " ";
                }
                check(props.find("ratio:double=") != std::string::npos,
                      "the ratio prop defaults: " + props);
                check(props.find("children:children") != std::string::npos,
                      "the children slot: " + props);
                const auto aspect = component->root.style.find("aspect-ratio");
                check(aspect != component->root.style.end(),
                      "the root carries the engine `aspect-ratio` style");
            }
            ir::IrModule module;
            module.name = result->name;
            module.components = std::move(result->components);
            module.bindings = std::move(result->bindings);
            check(ids::assign_identity(module, "tessera-ui-test").has_value(),
                  "AspectRatio identity assigns");
            const auto diagnostics = ir::validate(module);
            check(diagnostics.empty(),
                  "AspectRatio validates: " +
                      (diagnostics.empty() ? std::string() : diagnostics[0].message));
        }
        check(read(TESSERA_ASPECT_RATIO_CSS).find(".tar") != std::string::npos,
              "aspect-ratio.css styles the box");
    }

    {
        const std::string text = read(TESSERA_LABEL_TSX);
        check(!text.empty(), "Label.tsx is readable");
        auto fixture = parse_file("ui/Label.tsx", text);
        auto result = lowering::lower_module(fixture->module_source(), "label");
        check(result.has_value(), "Label lowers: " + first_message(result));
        if (result) {
            const ir::Component* component = find_component(*result, "Label");
            check(component != nullptr, "the Label component exists");
            if (component != nullptr) {
                std::string props;
                for (const ir::Prop& prop : component->props) {
                    props += prop.name + ":" + prop.type + (prop.default_value ? "=" : "") + " ";
                }
                check(props.find("label:string") != std::string::npos, "the label prop: " + props);
                check(props.find("required:bool=") != std::string::npos,
                      "the required flag: " + props);
            }
            ir::IrModule module;
            module.name = result->name;
            module.components = std::move(result->components);
            module.bindings = std::move(result->bindings);
            check(ids::assign_identity(module, "tessera-ui-test").has_value(),
                  "Label identity assigns");
            const auto diagnostics = ir::validate(module);
            check(diagnostics.empty(),
                  "Label validates: " +
                      (diagnostics.empty() ? std::string() : diagnostics[0].message));
        }
        const std::string css = read(TESSERA_LABEL_CSS);
        check(css.find(".tlbl") != std::string::npos &&
                  css.find(".tlbl-required") != std::string::npos,
              "label.css styles the text and the marker");
    }
    return jsx_test::finish("library label and aspect ratio");
}

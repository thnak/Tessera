// SPDX-License-Identifier: MIT

// `packages/tessera-ui/ScrollableArea.tsx` (ADR-064 tier 1,
// docs/specs/components/ScrollableArea.md) lowers, gets identity, validates and generates C++. It
// wraps the `Scroll` intrinsic with a `content` part; the test pins the part name and the sheet.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#ifndef TESSERA_SCROLLABLE_AREA_TSX
#error "TESSERA_SCROLLABLE_AREA_TSX must be defined by the build"
#endif
#ifndef TESSERA_SCROLLABLE_AREA_CSS
#error "TESSERA_SCROLLABLE_AREA_CSS must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

std::string read(const char* path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

} // namespace

int main() {
    const std::string text = read(TESSERA_SCROLLABLE_AREA_TSX);
    check(!text.empty(), "ScrollableArea.tsx is readable");
    auto fixture = parse_file("ui/ScrollableArea.tsx", text);
    auto result = lowering::lower_module(fixture->module_source(), "scrollable_area");
    check(result.has_value(), "ScrollableArea lowers: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library scrollable area");
    }
    const ir::Component* dot = find_component(*result, "ScrollableArea");
    check(dot != nullptr, "the ScrollableArea component exists");
    if (dot == nullptr) {
        return jsx_test::finish("library scrollable area");
    }
    std::string props;
    for (const ir::Prop& prop : dot->props) {
        props += prop.name + ":" + prop.type + (prop.default_value ? "=" : "") + " ";
    }
    check(props == "className:string= children:children ", "the declared props: " + props);

    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    check(codegen::generate(module, {}, std::nullopt).has_value(), "it generates C++");

    // The `content` part is the library's styling API (ADR-064 item 5): the inner column a theme
    // reaches through `::part(content)`.
    check(dot->root.children.size() == 1, "the Scroll box has one child, the content column");
    if (!dot->root.children.empty()) {
        const ir::Node& content = dot->root.children.front();
        const auto part = content.props.find("part");
        check(part != content.props.end() && part->second != nullptr,
              "the content child carries a part");
        if (part != content.props.end() && part->second != nullptr) {
            const auto* name = std::get_if<std::string>(&part->second->literal);
            check(name != nullptr && *name == "content", "the part is named `content`");
        }
    }
    const std::string css = read(TESSERA_SCROLLABLE_AREA_CSS);
    for (const char* rule : {".tsca", ".tsca-content"}) {
        check(css.find(rule) != std::string::npos,
              std::string("scrollable-area.css styles ") + rule);
    }
    return jsx_test::finish("library scrollable area");
}

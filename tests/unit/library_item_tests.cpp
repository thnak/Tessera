// SPDX-License-Identifier: MIT

// `packages/tessera-ui/Item.tsx` (ADR-064 tier 5, docs/specs/components/Item.md) lowers, gets
// identity, validates and generates C++. It is presentational (no state, no press state, no copy
// of the selection) but its required `onSelect` is one handler, so the hook-free
// `--emit-library-cpp` registry does not carry it; the ordinary path is what `Tab`, `Radio` and
// `ToggleButton` use too. The test pins the row contract: a focusable `listitem` named by `label`
// that reports `aria-disabled`, an activation guarded by `disabled`, and a `ti-selected` class
// (a `listitem` may not carry `aria-selected`). The sheet must style every class the component can
// set, and the `item` and `label` parts are the public styling API.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <variant>

#ifndef TESSERA_ITEM_TSX
#error "TESSERA_ITEM_TSX must be defined by the build"
#endif
#ifndef TESSERA_ITEM_CSS
#error "TESSERA_ITEM_CSS must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

std::string read(const char* path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// The literal text of a string prop, or empty when the prop is absent or not a literal.
std::string literal_prop(const ir::Node& node, const char* name) {
    const auto found = node.props.find(name);
    if (found == node.props.end() || !found->second ||
        found->second->kind != ir::ExprKind::Literal) {
        return {};
    }
    const auto* text = std::get_if<std::string>(&found->second->literal);
    return text == nullptr ? std::string() : *text;
}

} // namespace

int main() {
    const std::string text = read(TESSERA_ITEM_TSX);
    check(!text.empty(), "Item.tsx is readable");
    auto fixture = parse_file("packages/tessera-ui/Item.tsx", text);
    auto result = lowering::lower_module(fixture->module_source(), "item");
    check(result.has_value(), "Item lowers: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library item");
    }
    const ir::Component* item = find_component(*result, "Item");
    check(item != nullptr, "the Item component exists");
    if (item == nullptr) {
        return jsx_test::finish("library item");
    }
    std::string props;
    for (const ir::Prop& prop : item->props) {
        props += prop.name + ":" + prop.type + (prop.default_value ? "=" : "") + " ";
    }
    check(props ==
              "label:string selected:bool= disabled:bool= onSelect:callback children:children ",
          "the declared props: " + props);
    check(item->state.empty() && item->refs.empty() && item->animated_values.empty(),
          "the Item holds no state of its own (FR4, DEC3)");

    const ir::Node& root = item->root;
    check(root.kind == ir::NodeKind::View, "the row is a View");
    check(literal_prop(root, "role") == "listitem", "the default row is a `listitem` (FR6)");
    check(literal_prop(root, "part") == "item", "the root declares the `item` part");
    check(root.props.find("aria-label") != root.props.end(), "the row is named by `label` (AR1)");
    check(root.props.find("aria-disabled") != root.props.end(), "the row reports `aria-disabled`");
    check(root.props.find("aria-selected") == root.props.end(),
          "a `listitem` carries no `aria-selected` (section 9)");
    check(root.props.find("tabIndex") != root.props.end(), "the row is focusable (FR7)");
    check(root.events.find("onClick") != root.events.end(), "a click activates the row (FR1)");
    check(root.events.find("onKeyDown") != root.events.end(),
          "Enter and Space are the Item's own activation path (FR1)");
    check(root.children.size() == 1 && root.children.front().kind == ir::NodeKind::View,
          "the label content sits in one column");
    if (root.children.size() == 1) {
        check(literal_prop(root.children.front(), "className") == "titem-label",
              "the content column carries `titem-label`");
    }

    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    check(codegen::generate(module, {}, std::nullopt).has_value(), "it generates C++");

    const std::string css = read(TESSERA_ITEM_CSS);
    for (const char* rule : {".titem", ".titem-label", ".ti-selected", ".ti-disabled"}) {
        check(css.find(rule) != std::string::npos, std::string("item.css styles ") + rule);
    }
    check(css.find(":focus-visible") != std::string::npos, "item.css draws a focus ring");
    check(css.find("text-overflow") != std::string::npos,
          "the row truncates with an ellipsis (FR5)");
    return jsx_test::finish("library item");
}

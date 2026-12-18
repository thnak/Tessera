// SPDX-License-Identifier: MIT

// `packages/tessera-ui/Item.tsx` (ADR-064 tier 5, docs/specs/components/Item.md) lowers, gets
// identity, validates and generates C++. It is presentational (no state, no press state, no copy
// of the selection) but its required `onSelect` is one handler, so the hook-free
// `--emit-library-cpp` registry does not carry it; the ordinary path is what `Tab`, `Radio` and
// `ToggleButton` use too. The test pins the row contract: a focusable row named by `label` that
// reports `aria-disabled`, an activation guarded by `disabled`, and a `ti-selected` class. The
// role is the `as` expression (FR6): `row`/anything else is a `listitem` with no `aria-selected`,
// `option` carries it, `menuitem` never does. The sheet must style every class the component can
// set, and the `item` and `label` parts are the public styling API.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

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

bool contains(const std::string& haystack, std::string_view needle) {
    return haystack.find(needle) != std::string::npos;
}

// The string literal an expression carries when it is one (`"option"`, `""`).
std::optional<std::string> literal_text_of(const ir::Expr* expr) {
    if (expr == nullptr || expr->kind != ir::ExprKind::Literal) {
        return std::nullopt;
    }
    const auto* text = std::get_if<std::string>(&expr->literal);
    if (text == nullptr) {
        return std::nullopt;
    }
    return *text;
}

// Every string literal of a nested conditional, then-branch before else-branch (`option`,
// `menuitem`, `listitem` for the role; `"true"`/`"false"`/`""` for aria-selected).
void collect_leaves(const ir::Expr* expr, std::vector<std::string>& leaves) {
    if (expr == nullptr) {
        return;
    }
    if (expr->kind == ir::ExprKind::Conditional && expr->operands.size() == 3) {
        collect_leaves(expr->operands[1].get(), leaves);
        collect_leaves(expr->operands[2].get(), leaves);
        return;
    }
    if (const std::optional<std::string> text = literal_text_of(expr)) {
        leaves.push_back(*text);
    }
}

std::vector<std::string> conditional_leaves(const ir::Expr* expr) {
    std::vector<std::string> leaves;
    collect_leaves(expr, leaves);
    return leaves;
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
    check(props == "label:string as:string= selected:bool= disabled:bool= onSelect:callback "
                   "children:children ",
          "the declared props: " + props);

    // The `as` default is the row form (AR1): ask for anything that is not `option`/`menuitem`
    // and the row is a `listitem`.
    const ir::Prop* as_prop = nullptr;
    for (const ir::Prop& prop : item->props) {
        if (prop.name == "as") {
            as_prop = &prop;
        }
    }
    check(as_prop != nullptr && as_prop->default_value != nullptr &&
              literal_text_of(as_prop->default_value.get()) == std::optional<std::string>("row"),
          "the `as` default is `row` (AR1)");
    check(item->state.empty() && item->refs.empty() && item->animated_values.empty(),
          "the Item holds no state of its own (FR4, DEC3)");

    const ir::Node& root = item->root;
    check(root.kind == ir::NodeKind::View, "the row is a View");
    // The role is the `as` expression (FR6): `option` and `menuitem` select their roles and
    // anything else is the `row` form, a `listitem`.
    const auto role_prop = root.props.find("role");
    check(role_prop != root.props.end(), "the row carries a role (FR6)");
    if (role_prop != root.props.end()) {
        check(conditional_leaves(role_prop->second.get()) ==
                  std::vector<std::string>{"option", "menuitem", "listitem"},
              "the role is `option`/`menuitem`/`listitem` by `as`, else the row form: " +
                  expr_text(role_prop->second.get()));
    }
    check(literal_prop(root, "part") == "item", "the root declares the `item` part");
    check(root.props.find("aria-label") != root.props.end(), "the row is named by `label` (AR1)");
    check(root.props.find("aria-disabled") != root.props.end(), "the row reports `aria-disabled`");
    // `aria-selected` belongs only to the `option` form (FR6): it is `"true"`/`"false"` there and
    // the empty value — no attribute at all — in the `row` and `menuitem` forms.
    const auto selected_prop = root.props.find("aria-selected");
    check(selected_prop != root.props.end(), "the row carries `aria-selected` in one form (FR6)");
    if (selected_prop != root.props.end()) {
        check(conditional_leaves(selected_prop->second.get()) ==
                  std::vector<std::string>{"true", "false", ""},
              "aria-selected is present only in the option form: " +
                  expr_text(selected_prop->second.get()));
    }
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
    const auto generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(), "it generates C++");
    if (generated) {
        std::string source;
        for (const codegen::GeneratedFile& file : *generated) {
            source += file.text;
        }
        // The role is dynamic metadata applied at run time, and the empty aria-selected of the
        // row/menuitem forms removes the pair instead of storing an empty value.
        check(contains(source, "set_role(meta_") && contains(source, "\"option\"") &&
                  contains(source, "\"menuitem\"") && contains(source, "\"listitem\""),
              "the generated row applies the `as` role at run time (FR6)");
        check(contains(source, "remove_aria(tessera::ui::AriaKey::Selected)"),
              "the generated row drops aria-selected outside the option form (FR6)");
        check(contains(source, "set_aria(tessera::ui::AriaKey::Selected"),
              "the generated row sets aria-selected in the option form (FR6)");
        check(contains(source, "prevent_default = true"),
              "the row form claims Enter/Space before selecting (FR1)");
    }

    const std::string css = read(TESSERA_ITEM_CSS);
    for (const char* rule : {".titem", ".titem-label", ".ti-selected", ".ti-disabled"}) {
        check(css.find(rule) != std::string::npos, std::string("item.css styles ") + rule);
    }
    check(css.find(":focus-visible") != std::string::npos, "item.css draws a focus ring");
    check(css.find("text-overflow") != std::string::npos,
          "the row truncates with an ellipsis (FR5)");
    return jsx_test::finish("library item");
}

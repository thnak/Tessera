// SPDX-License-Identifier: MIT

#include "attribute_declarations.hpp"
#include "tessera/foundation/value/color_value.hpp"

#include <string>

namespace tessera::ui::style {
namespace {

constexpr std::string_view kAttributePrefix = "-attr-";

bool same_paint_value(const ComputedStyle& a, const ComputedStyle& b, std::string_view name) {
    const PropertyId id = property_id(name);
    if (a.typed_color(id) != b.typed_color(id) || a.keyword(id) != b.keyword(id)) {
        return false;
    }
    const StyleValue left = a.find_normalized(name);
    const StyleValue right = b.find_normalized(name);
    if (left == nullptr || right == nullptr) {
        return left == nullptr && right == nullptr;
    }
    return *left == *right;
}

} // namespace

bool is_attribute_declaration(std::string_view name) noexcept {
    return name.starts_with(kAttributePrefix);
}

// As in a browser, a presentation attribute loses to every stylesheet rule and inline declaration
// of the node and wins over an inherited value. The cascade does not record where a value came
// from, so "a value that differs from the parent's" stands for "a rule of this node declared it".
void apply_attribute_declarations(const Node& node, ComputedStyle& result,
                                  const ComputedStyle* parent) {
    static const ComputedStyle kInitial{};
    for (const Node::InlineStyleDeclaration& declaration : node.inline_style()) {
        if (!is_attribute_declaration(declaration.name())) {
            continue;
        }
        const std::string_view name = declaration.name().substr(kAttributePrefix.size());
        if (same_paint_value(result, parent != nullptr ? *parent : kInitial, name)) {
            result.set(std::string(name), std::string(declaration.value()));
        }
    }
}

} // namespace tessera::ui::style

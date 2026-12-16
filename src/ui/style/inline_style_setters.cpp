// SPDX-License-Identifier: MIT
//
// Typed inline-style setters for `NodeMetadata` (ADR-085 slice 6). They live in `tessera_style`
// because `tessera_style` links `tessera_scene` and not the reverse: the canonical text and typed
// parse helpers are in this library, while the storage primitive is
// `NodeMetadata::set_inline_style_impl` in `tessera_scene`.

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/node_metadata.hpp"
#include "tessera/ui/style/computed_value.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>

namespace tessera::ui {
namespace {

std::string_view bounded_view(std::string_view text, std::size_t max_bytes) {
    return text.substr(0, std::min(text.size(), max_bytes));
}

bool scalar_typed_value(const style::ComputedValue& value) noexcept {
    switch (value.tag) {
    case style::ValueTag::Number:
    case style::ValueTag::Integer:
    case style::ValueTag::Length:
    case style::ValueTag::Percent:
    case style::ValueTag::Time:
    case style::ValueTag::Angle:
        return true;
    default:
        return false;
    }
}

} // namespace

StyleWrite NodeMetadata::set_inline_style(style::PropertyId property, style::ComputedValue value) {
    if (property == style::PropertyId::Count || !scalar_typed_value(value)) {
        return {};
    }
    value.id = property;
    const std::string text = style::scalar_value_text(value);
    if (text.empty()) {
        return {};
    }
    return set_inline_style_impl(style::property_name(property), text, property, value);
}

StyleWrite NodeMetadata::set_inline_style(style::PropertyId property, std::string_view value) {
    if (property == style::PropertyId::Count) {
        return {};
    }
    const std::string_view bounded = bounded_view(value, kMaxInlineStyleValueBytes);
    style::TypedTables tables;
    if (const auto parsed = style::parse_typed_value(property, bounded, tables);
        parsed && scalar_typed_value(*parsed)) {
        style::ComputedValue typed = *parsed;
        typed.id = property;
        const std::string text = style::scalar_value_text(typed);
        if (!text.empty()) {
            return set_inline_style_impl(style::property_name(property), text, property, typed);
        }
    }
    // Table-backed values (keyword, colour, aggregate) and holes keep the raw text declaration;
    // the style pass still validates and resolves them, and slice 7 deletes that text path.
    return set_inline_style_impl(style::property_name(property), bounded, style::PropertyId::Count,
                                 {});
}

bool NodeMetadataApi::set_inline_style(style::PropertyId property, style::ComputedValue value) {
    Node& self = node();
    const StyleWrite write = self.slot<NodeMetadata>().set_inline_style(property, value);
    self.mark_dirty(write.dirty);
    return write.accepted;
}

bool NodeMetadataApi::set_inline_style(style::PropertyId property, std::string_view value) {
    Node& self = node();
    const StyleWrite write = self.slot<NodeMetadata>().set_inline_style(property, value);
    self.mark_dirty(write.dirty);
    return write.accepted;
}

} // namespace tessera::ui

// SPDX-License-Identifier: MIT
//
// Typed inline-style setters for `NodeMetadata` (ADR-085 slice 6). Split from node_metadata.cpp
// to keep that TU under the source-size limit; the raw text setter and its declaration table stay
// there and delegate to the shared implementation below.

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/node_metadata.hpp"
#include "tessera/ui/style/computed_value.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>

namespace tessera::ui {
namespace {

// Element metadata is borrowed (docs/design/scene-graph.md section 5), so a cap only shortens the
// view; it never copies or allocates.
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

StyleWrite NodeMetadata::set_inline_style_impl(std::string_view name, std::string_view value,
                                               style::PropertyId property,
                                               style::ComputedValue typed) {
    const std::string_view bounded_name = bounded_view(name, kMaxInlineStyleNameBytes);
    if (bounded_name.empty()) {
        return {};
    }
    const std::string_view bounded_value = bounded_view(value, kMaxInlineStyleValueBytes);
    const bool owned = typed.tag != style::ValueTag::None;
    if (!inline_style_) {
        inline_style_ = std::make_unique<InlineStyleTable>();
    }
    InlineStyleTable& table = *inline_style_;
    const auto store = [&](std::size_t i) {
        if (owned) {
            table.owned_values[i].assign(bounded_value);
            table.items[i].value = table.owned_values[i];
        } else {
            table.owned_values[i].clear();
            table.items[i].value = bounded_value;
        }
        table.items[i].property = property;
        table.items[i].typed = typed;
    };
    for (std::size_t i = 0; i < table.count; ++i) {
        if (table.items[i].name != bounded_name) {
            continue;
        }
        const bool same = table.items[i].value == bounded_value &&
                          table.items[i].property == property && table.items[i].typed == typed;
        if (same) {
            return {true, Dirty::Clean};
        }
        store(i);
        return {true, Dirty::Style};
    }
    if (table.count == kMaxInlineStyleDeclarations) {
        return {};
    }
    table.items[table.count] = InlineStyleDeclaration{bounded_name, {}, property, typed};
    store(table.count);
    ++table.count;
    return {true, Dirty::Style};
}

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

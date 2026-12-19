// SPDX-License-Identifier: MIT
//
// The inline-style storage primitive of `NodeMetadata` (ADR-085 slices 6 and 7c). Split from
// node_metadata.cpp to keep that TU under the source-size limit. The typed setters live in
// `tessera_style` (`src/ui/style/stylesheet/inline_style_setters.cpp`) because `tessera_style`
// links `tessera_scene` and not the reverse; this TU stays free of style-library symbols.
//
// A typed declaration stores only its `PropertyId` and eight-byte `ComputedValue`; its name is the
// static canonical property name and its text is derived on demand, so the node owns no canonical
// value text (slice 7c). A raw text declaration stores the caller's borrowed name and value views.

#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/node_metadata.hpp"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string_view>

namespace tessera::ui {
namespace {

// Element metadata is borrowed (docs/design/scene-graph.md section 5), so a cap only shortens the
// view; it never copies or allocates.
std::string_view bounded_view(std::string_view text, std::size_t max_bytes) {
    return text.substr(0, std::min(text.size(), max_bytes));
}

bool inline_typed_value(const style::ComputedValue& value) noexcept {
    switch (value.tag) {
    case style::ValueTag::Number:
    case style::ValueTag::Integer:
    case style::ValueTag::Length:
    case style::ValueTag::Percent:
    case style::ValueTag::Time:
    case style::ValueTag::Angle:
        return true;
    case style::ValueTag::InlineKeyword:
        return value.payload != 0;
    case style::ValueTag::InlineColor:
        return value.payload < style::inline_typed_tables().colors.size();
    case style::ValueTag::InlineRef:
        return value.payload < style::inline_typed_tables().aggregates.size();
    default:
        return false;
    }
}

} // namespace

StyleWrite NodeMetadata::set_inline_style(style::PropertyId property, style::ComputedValue value) {
    if (property == style::PropertyId::Count || !inline_typed_value(value)) {
        return {};
    }
    value.id = property;
    return set_inline_style_impl(style::property_name(property), {}, property, value);
}

bool NodeMetadataApi::set_inline_style(style::PropertyId property, style::ComputedValue value) {
    Node& self = node();
    const StyleWrite write = self.slot<NodeMetadata>().set_inline_style(property, value);
    self.mark_dirty(write.dirty);
    return write.accepted;
}

StyleWrite NodeMetadata::set_inline_style_impl(std::string_view name, std::string_view value,
                                               style::PropertyId property,
                                               style::ComputedValue typed) {
    const bool is_typed =
        typed.tag != style::ValueTag::None && property != style::PropertyId::Count;
    const std::string_view stored_name =
        is_typed ? style::property_name(property) : bounded_view(name, kMaxInlineStyleNameBytes);
    if (stored_name.empty()) {
        return {};
    }
    const std::string_view stored_value =
        is_typed ? std::string_view{} : bounded_view(value, kMaxInlineStyleValueBytes);
    if (!inline_style_) {
        inline_style_ = std::make_unique<InlineStyleTable>();
    }
    InlineStyleTable& table = *inline_style_;
    const InlineStyleDeclaration next =
        is_typed ? InlineStyleDeclaration::typed_value(property, typed)
                 : InlineStyleDeclaration::text(stored_name, stored_value);
    for (std::size_t i = 0; i < table.count; ++i) {
        if (table.items[i].name() != stored_name) {
            continue;
        }
        if (table.items[i] == next) {
            return {true, Dirty::Clean};
        }
        table.items[i] = next;
        return {true, Dirty::Style};
    }
    if (table.count == kMaxInlineStyleDeclarations) {
        return {};
    }
    table.items[table.count++] = next;
    return {true, Dirty::Style};
}

} // namespace tessera::ui

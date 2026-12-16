// SPDX-License-Identifier: MIT
//
// The inline-style storage primitive of `NodeMetadata` (ADR-085 slice 6). Split from
// node_metadata.cpp to keep that TU under the source-size limit. The typed setters live in
// `tessera_style` (`src/ui/style/inline_style_setters.cpp`) because `tessera_style` links
// `tessera_scene` and not the reverse; this TU stays free of style-library symbols.

#include "tessera/ui/scene/node_metadata.hpp"
#include "tessera/ui/style/computed_value.hpp"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

namespace tessera::ui {
namespace {

// Element metadata is borrowed (docs/design/scene-graph.md section 5), so a cap only shortens the
// view; it never copies or allocates.
std::string_view bounded_view(std::string_view text, std::size_t max_bytes) {
    return text.substr(0, std::min(text.size(), max_bytes));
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
    if (owned && !table.owned_values) {
        table.owned_values = std::make_unique<std::string[]>(kMaxInlineStyleDeclarations);
    }
    const auto store = [&](std::size_t i) {
        if (owned) {
            table.owned_values[i].assign(bounded_value);
            table.items[i].value = table.owned_values[i];
        } else {
            if (table.owned_values) {
                table.owned_values[i].clear();
            }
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

} // namespace tessera::ui

// SPDX-License-Identifier: MIT
//
// The dynamic typed inline-style setter for `NodeMetadata` (ADR-085 slices 6 and 7b). It lives in
// `tessera_style` because it calls this library's parse helper; the scalar `(PropertyId,
// ComputedValue)` overload and the storage primitive live in `tessera_scene` so a scene-level
// writer can build a typed value without the style library.

#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/node_metadata.hpp"
#include "tessera/ui/style/values/typed_parse.hpp"

#include <algorithm>
#include <cstddef>
#include <string_view>

namespace tessera::ui {
namespace {

std::string_view bounded_view(std::string_view text, std::size_t max_bytes) {
    return text.substr(0, std::min(text.size(), max_bytes));
}

} // namespace

StyleWrite NodeMetadata::set_inline_style(style::PropertyId property, std::string_view value) {
    if (property == style::PropertyId::Count) {
        return {};
    }
    const std::string_view bounded = bounded_view(value, kMaxInlineStyleValueBytes);
    if (const auto parsed = style::parse_inline_typed_value(property, bounded)) {
        style::ComputedValue typed = *parsed;
        typed.id = property;
        return set_inline_style_impl(style::property_name(property), {}, property, typed);
    }
    // Holes, relative units, open-ended values and invalid text keep a raw text declaration, which
    // the style pass still validates and resolves; the value stays borrowed from the caller.
    return set_inline_style_impl(style::property_name(property), bounded, style::PropertyId::Count,
                                 {});
}

bool NodeMetadataApi::set_inline_style(style::PropertyId property, std::string_view value) {
    Node& self = node();
    const StyleWrite write = self.slot<NodeMetadata>().set_inline_style(property, value);
    self.mark_dirty(write.dirty);
    return write.accepted;
}

} // namespace tessera::ui

// SPDX-License-Identifier: MIT
//
// The process-wide inline value tables and builders (ADR-085 slice 7b). They live in
// `tessera_scene`, the library below `tessera_style`, so a scene-level writer (the overlay host)
// can build a typed keyword/colour value without referencing the style library; `tessera_style`
// links this library and uses the same table in `parse_inline_typed_value` and its readers.

#include "tessera/foundation/value/symbol.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/foundation/value/typed_tables.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>

namespace tessera::ui::style {

TypedTables& inline_typed_tables() {
    // Intentionally never destroyed, like `symbols()`: a computed style read during static teardown
    // must not observe a destroyed table.
    static TypedTables* const tables = new TypedTables();
    return *tables;
}

std::uint32_t ColorTable::intern(const ColorRgba& color) {
    const std::string_view key(reinterpret_cast<const char*>(&color), sizeof(ColorRgba));
    if (const auto found = index_.find(key); found != index_.end()) {
        return found->second;
    }
    const auto index = static_cast<std::uint32_t>(colors_.size());
    colors_.push_back(color);
    index_.emplace(std::string(key), index);
    return index;
}

const ColorRgba& ColorTable::at(std::uint32_t index) const {
    static const ColorRgba kEmpty{};
    return index < colors_.size() ? colors_[index] : kEmpty;
}

ComputedValue inline_keyword_value(std::string_view keyword) {
    std::string lowered(keyword);
    std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    ComputedValue value;
    value.tag = ValueTag::InlineKeyword;
    value.payload = static_cast<std::uint32_t>(symbols().intern(lowered));
    return value;
}

ComputedValue inline_color_value(const ColorRgba& color) {
    ComputedValue value;
    value.tag = ValueTag::InlineColor;
    value.payload = inline_typed_tables().colors.intern(color);
    return value;
}

} // namespace tessera::ui::style

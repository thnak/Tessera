// SPDX-License-Identifier: MIT
//
// Reading computed CSS values: the typed keyword and number helpers the layout code shares. The
// half of this file that faced the old engine (the function that copied a computed style onto a
// `YGNode`) was deleted with the adapter in ADR-143 slice 7; what remains is engine-neutral and is
// also used by the formatting contexts. The definitions live in `layout_tokens.cpp`, split out of
// the old `layout_style.cpp`, which was at its source-size budget.

#pragma once

#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/style_value.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::layout::detail {

// Lower-cases ASCII and trims whitespace of CSS keyword/number tokens.
[[nodiscard]] inline std::string lower(std::string_view value) {
    return ::tessera::detail::lower(value);
}
[[nodiscard]] inline std::string trim(std::string_view value) {
    std::string out;
    out.assign(::tessera::detail::trim(value));
    return out;
}

// True when `value` is non-null and equals `keyword` after trim + lower-casing. Allocation-free:
// the old style application asked this ~32 times per node, and the `lower(trim(...))` form it used
// to take allocated two `std::string`s per call (issue #735).
[[nodiscard]] bool is_keyword(style::StyleValue value, std::string_view keyword);

[[nodiscard]] bool equals_keyword(std::string_view value, std::string_view keyword) noexcept;

// One typed keyword read per property, shared by its comparisons; `text` is the raw fallback when
// the value is a hole or a hand-built style (ADR-085 slice 4).
struct KeywordRead {
    std::string_view typed;
    style::StyleValue text;

    [[nodiscard]] bool is(std::string_view keyword) const {
        if (!typed.empty()) {
            return typed == keyword;
        }
        return text != nullptr && equals_keyword(*text, keyword);
    }
};

[[nodiscard]] KeywordRead read_keyword(const style::ComputedStyle& style, style::PropertyId id);
[[nodiscard]] inline KeywordRead read_keyword(const style::ComputedStyle& style,
                                              style::PropertyRef name) {
    return read_keyword(style, name.id);
}
[[nodiscard]] std::optional<float> number_property(const style::ComputedStyle& style,
                                                   style::PropertyRef name);

// True when `style`'s effective value for `id` is `keyword`: reads the typed keyword when the
// cascade or registry default carries one (ADR-085 slice 4), else the text value.
[[nodiscard]] bool is_property_keyword(const style::ComputedStyle& style, style::PropertyId id,
                                       std::string_view keyword);

// The property's keyword text as a view: the typed keyword when the style carries one, else the
// raw/default text; null for a typed non-keyword value (no derived text view is built).
[[nodiscard]] style::StyleValue keyword_or_raw(const style::ComputedStyle& style,
                                               style::PropertyId id);

// The user-agent sheet's `align-self` for a control (Button): an inline-block in a block parent
// takes its own width, but a flex item of a flex container stretches like any other (Chrome
// blockifies it). The sheet cannot test the parent's display, so it writes this marker; the
// layout reads it as `auto` and the block-fill rules turn it into `flex-start`.
inline constexpr std::string_view kInlineAlignSelf = "-tessera-inline";

} // namespace tessera::ui::layout::detail

// SPDX-License-Identifier: MIT
//
// Computed style -> the scroll controller's snap records
// (include/tessera/ui/scene/scroll_snap.hpp): `scroll-snap-type` and `scroll-padding-*` of a snap
// container, `scroll-snap-align` and `scroll-margin-*` of a snap area. The grammar was validated at
// the cascade
// (`scroll_snap_values.cpp`), so a form this does not model leaves the property at its default.

#include "gradient_internal.hpp"
#include "scroll_snap_style.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll_snap.hpp"
#include "tessera/ui/style/property_id.hpp"

#include <array>
#include <cctype>
#include <string>
#include <string_view>

namespace tessera::ui::style {
namespace {

using tessera::detail::lower;
using tessera::detail::trim;

constexpr float kRootFontPx = 16.0f;

std::string value_text(const ComputedStyle& style, PropertyId id) {
    const auto value = style.find(id);
    return value == nullptr ? std::string() : lower(trim(*value));
}

// Splits on spaces, at most four words (the longest valid value of these properties is two).
std::size_t split_words(const std::string& text, std::array<std::string_view, 4>& out) {
    std::size_t count = 0;
    std::size_t start = std::string::npos;
    for (std::size_t i = 0; i <= text.size() && count < out.size(); ++i) {
        const bool space =
            i == text.size() || std::isspace(static_cast<unsigned char>(text[i])) != 0;
        if (!space && start == std::string::npos) {
            start = i;
        } else if (space && start != std::string::npos) {
            out[count++] = std::string_view(text).substr(start, i - start);
            start = std::string::npos;
        }
    }
    return count;
}

float font_px(const ComputedStyle& style) {
    const auto value = style.find(PropertyId::FontSize);
    if (value == nullptr) {
        return kRootFontPx;
    }
    return detail::parse_px_length(*value).value_or(kRootFontPx);
}

// A `<length-percentage>` (or `auto`, which is zero): px and the absolute units, `em`/`rem`
// against the node's font size and the 16 px root, and `%`.
SnapLength length_of(std::string_view word, float font) {
    SnapLength out;
    if (word.empty() || word == "auto") {
        return out;
    }
    float number = 0.0f;
    std::string unit;
    if (!detail::parse_number(std::string(word), number, unit)) {
        return out;
    }
    if (unit == "%") {
        out.value = number;
        out.percent = true;
    } else if (unit == "em") {
        out.value = number * font;
    } else if (unit == "rem") {
        out.value = number * kRootFontPx;
    } else if (const auto px = detail::parse_px_length(word)) {
        out.value = *px;
    }
    return out;
}

SnapInsets insets_of(const ComputedStyle& style, PropertyId top, PropertyId right,
                     PropertyId bottom, PropertyId left) {
    const float font = font_px(style);
    return SnapInsets{
        length_of(value_text(style, top), font), length_of(value_text(style, right), font),
        length_of(value_text(style, bottom), font), length_of(value_text(style, left), font)};
}

SnapAlign align_of(std::string_view word) {
    if (word == "start") {
        return SnapAlign::Start;
    }
    if (word == "end") {
        return SnapAlign::End;
    }
    if (word == "center") {
        return SnapAlign::Center;
    }
    return SnapAlign::None;
}

SnapContainer container_of(const ComputedStyle& style, const std::string& type) {
    SnapContainer out;
    std::array<std::string_view, 4> words{};
    const std::size_t count = split_words(type, words);
    if (count == 0 || words[0] == "none") {
        return out;
    }
    const std::string_view axis = words[0];
    if (axis == "x" || axis == "inline") {
        out.axis = SnapAxis::X;
    } else if (axis == "y" || axis == "block") {
        out.axis = SnapAxis::Y;
    } else if (axis == "both") {
        out.axis = SnapAxis::Both;
    }
    out.strictness = count > 1 && words[1] == "mandatory" ? SnapStrictness::Mandatory
                                                          : SnapStrictness::Proximity;
    out.padding = insets_of(style, PropertyId::ScrollPaddingTop, PropertyId::ScrollPaddingRight,
                            PropertyId::ScrollPaddingBottom, PropertyId::ScrollPaddingLeft);
    return out;
}

// `scroll-snap-align: <block> <inline>?`: one value applies to both axes.
SnapArea area_of(const ComputedStyle& style, const std::string& align) {
    SnapArea out;
    std::array<std::string_view, 4> words{};
    const std::size_t count = split_words(align, words);
    if (count == 0) {
        return out;
    }
    out.y = align_of(words[0]);
    out.x = count > 1 ? align_of(words[1]) : out.y;
    if (out.x != SnapAlign::None || out.y != SnapAlign::None) {
        out.margin = insets_of(style, PropertyId::ScrollMarginTop, PropertyId::ScrollMarginRight,
                               PropertyId::ScrollMarginBottom, PropertyId::ScrollMarginLeft);
        out.stop_always = value_text(style, PropertyId::ScrollSnapStop) == "always";
    }
    return out;
}

} // namespace

bool apply_scroll_snap_style(Node& node, const ComputedStyle& style) {
    const bool container = scroll_snap::set_container(
        node, container_of(style, value_text(style, PropertyId::ScrollSnapType)));
    const bool area =
        scroll_snap::set_area(node, area_of(style, value_text(style, PropertyId::ScrollSnapAlign)));
    // Recorded for every node, not only snap participants: CSSOM View applies these to
    // `scrollIntoView` whether or not the container or the target takes part in snapping.
    const bool margin = scroll_snap::set_scroll_margin(
        node, insets_of(style, PropertyId::ScrollMarginTop, PropertyId::ScrollMarginRight,
                        PropertyId::ScrollMarginBottom, PropertyId::ScrollMarginLeft));
    const bool padding = scroll_snap::set_scroll_padding(
        node, insets_of(style, PropertyId::ScrollPaddingTop, PropertyId::ScrollPaddingRight,
                        PropertyId::ScrollPaddingBottom, PropertyId::ScrollPaddingLeft));
    return container || area || margin || padding;
}

} // namespace tessera::ui::style

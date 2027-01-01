// SPDX-License-Identifier: MIT
//
// Computed style -> the scroll controller's snap records
// (include/tessera/ui/scene/scroll_snap.hpp): `scroll-snap-type` and `scroll-padding-*` of a snap
// container, `scroll-snap-align` and `scroll-margin-*` of a snap area. The grammar was validated at
// the cascade
// (`scroll_snap_values.cpp`), so a form this does not model leaves the property at its default.

#include "scroll_snap_apply.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/typed_value.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll_snap.hpp"

#include <array>
#include <cctype>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style_apply {
namespace {

using style::ComputedStyle;
using style::PropertyId;
using style::Unit;
using style::ValueTag;

using tessera::detail::equals_lower;
using tessera::detail::trim;

constexpr float kRootFontPx = 16.0f;

std::string_view value_text(const ComputedStyle& style, PropertyId id) {
    // Typed delta first: a single keyword projects without building the derived text view; a
    // compound value (`x mandatory`, `start end`) stays raw and is read from storage. Comparisons
    // below are allocation-free case-insensitive so no per-node copy is made on the steady path.
    if (const auto typed = style.find_typed(id)) {
        if (typed->tag == ValueTag::Keyword || typed->tag == ValueTag::InlineKeyword) {
            return style.typed_keyword(id);
        }
        return {};
    }
    const auto value = style.find(id);
    return value == nullptr ? std::string_view{} : trim(*value);
}

// Splits on spaces, at most four words (the longest valid value of these properties is two).
std::size_t split_words(std::string_view text, std::array<std::string_view, 4>& out) {
    std::size_t count = 0;
    std::size_t start = std::string::npos;
    for (std::size_t i = 0; i <= text.size() && count < out.size(); ++i) {
        const bool space = i == text.size() || tessera::detail::is_css_whitespace(text[i]);
        if (!space && start == std::string::npos) {
            start = i;
        } else if (space && start != std::string::npos) {
            out[count++] = text.substr(start, i - start);
            start = std::string::npos;
        }
    }
    return count;
}

float font_px(const ComputedStyle& style) {
    // Computed font-size resolves to px at compute time; handle the typed relative forms too in
    // case a bare style carries one.
    const auto typed = style.effective_typed(PropertyId::FontSize);
    if (!typed) {
        return kRootFontPx;
    }
    if (typed->tag == ValueTag::Length) {
        const float value = typed->as_float();
        switch (typed->unit) {
        case Unit::Px:
        case Unit::None:
            return value;
        case Unit::Em:
        case Unit::Rem:
            return value * kRootFontPx;
        case Unit::Pt:
            return value * 4.0f / 3.0f;
        default:
            return kRootFontPx;
        }
    }
    if (typed->tag == ValueTag::Number) {
        return typed->as_float();
    }
    return kRootFontPx;
}

// A `<length-percentage>` (or `auto`, which is zero): px and the absolute units, `em`/`rem`
// against the node's font size and the 16 px root, and `%`.
SnapLength length_of(const ComputedStyle& style, PropertyId id, float font) {
    SnapLength out;
    const auto typed = style.effective_typed(id);
    if (!typed) {
        return out;
    }
    if (typed->tag == ValueTag::Percent) {
        out.value = typed->as_float();
        out.percent = true;
        return out;
    }
    if (typed->tag != ValueTag::Length) {
        // `auto`, a bare zero (the only valid unitless form) is zero; other keywords/numbers are
        // outside the snap grammar and stay zero.
        return out;
    }
    const float number = typed->as_float();
    switch (typed->unit) {
    case Unit::Px:
    case Unit::None:
        out.value = number;
        break;
    case Unit::Em:
        out.value = number * font;
        break;
    case Unit::Rem:
        out.value = number * kRootFontPx;
        break;
    case Unit::Pt:
        out.value = number * 4.0f / 3.0f;
        break;
    default:
        break;
    }
    return out;
}

SnapInsets insets_of(const ComputedStyle& style, PropertyId top, PropertyId right,
                     PropertyId bottom, PropertyId left) {
    const float font = font_px(style);
    return SnapInsets{length_of(style, top, font), length_of(style, right, font),
                      length_of(style, bottom, font), length_of(style, left, font)};
}

SnapAlign align_of(std::string_view word) {
    if (equals_lower(word, "start")) {
        return SnapAlign::Start;
    }
    if (equals_lower(word, "end")) {
        return SnapAlign::End;
    }
    if (equals_lower(word, "center")) {
        return SnapAlign::Center;
    }
    return SnapAlign::None;
}

SnapContainer container_of(const ComputedStyle& style, std::string_view type) {
    SnapContainer out;
    std::array<std::string_view, 4> words{};
    const std::size_t count = split_words(type, words);
    if (count == 0 || equals_lower(words[0], "none")) {
        return out;
    }
    const std::string_view axis = words[0];
    if (equals_lower(axis, "x") || equals_lower(axis, "inline")) {
        out.axis = SnapAxis::X;
    } else if (equals_lower(axis, "y") || equals_lower(axis, "block")) {
        out.axis = SnapAxis::Y;
    } else if (equals_lower(axis, "both")) {
        out.axis = SnapAxis::Both;
    }
    out.strictness = count > 1 && equals_lower(words[1], "mandatory") ? SnapStrictness::Mandatory
                                                                      : SnapStrictness::Proximity;
    out.padding = insets_of(style, PropertyId::ScrollPaddingTop, PropertyId::ScrollPaddingRight,
                            PropertyId::ScrollPaddingBottom, PropertyId::ScrollPaddingLeft);
    return out;
}

// `scroll-snap-align: <block> <inline>?`: one value applies to both axes.
SnapArea area_of(const ComputedStyle& style, std::string_view align) {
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
        out.stop_always = equals_lower(value_text(style, PropertyId::ScrollSnapStop), "always");
    }
    return out;
}

// A sticky inset: a length or percentage, or nothing for `auto` (and for forms this pass does not
// model, such as `calc()`).
std::optional<sticky::Inset> sticky_inset(const ComputedStyle& style, PropertyId id, float font) {
    const auto typed = style.effective_typed(id);
    if (!typed) {
        return std::nullopt;
    }
    if (typed->tag == ValueTag::Number) {
        return sticky::Inset{typed->as_float(), false}; // a bare number is px
    }
    if (typed->tag != ValueTag::Percent && typed->tag != ValueTag::Length) {
        return std::nullopt;
    }
    const SnapLength length = length_of(style, id, font);
    return sticky::Inset{length.value, length.percent};
}

} // namespace

std::optional<sticky::Insets> resolve_sticky_insets(const ComputedStyle& style) {
    if (!equals_lower(value_text(style, PropertyId::Position), "sticky")) {
        return std::nullopt;
    }
    const float font = font_px(style);
    sticky::Insets out{
        sticky_inset(style, PropertyId::Top, font), sticky_inset(style, PropertyId::Right, font),
        sticky_inset(style, PropertyId::Bottom, font), sticky_inset(style, PropertyId::Left, font)};
    // The logical inline insets win over their physical partners, as in layout.
    const bool rtl = equals_lower(value_text(style, PropertyId::Direction), "rtl");
    if (const auto start = sticky_inset(style, PropertyId::InsetInlineStart, font)) {
        (rtl ? out.right : out.left) = start;
    }
    if (const auto end = sticky_inset(style, PropertyId::InsetInlineEnd, font)) {
        (rtl ? out.left : out.right) = end;
    }
    return out;
}

SnapInputs resolve_snap_inputs(const ComputedStyle& style) {
    SnapInputs out;
    out.container = container_of(style, value_text(style, PropertyId::ScrollSnapType));
    out.area = area_of(style, value_text(style, PropertyId::ScrollSnapAlign));
    // Read for every style, not only snap participants: CSSOM View applies these to
    // `scrollIntoView` whether or not the container or the target takes part in snapping.
    out.margin = insets_of(style, PropertyId::ScrollMarginTop, PropertyId::ScrollMarginRight,
                           PropertyId::ScrollMarginBottom, PropertyId::ScrollMarginLeft);
    out.padding = insets_of(style, PropertyId::ScrollPaddingTop, PropertyId::ScrollPaddingRight,
                            PropertyId::ScrollPaddingBottom, PropertyId::ScrollPaddingLeft);
    return out;
}

bool apply_scroll_snap_inputs(Node& node, const SnapInputs& inputs) {
    const bool container = scroll_snap::set_container(node, inputs.container);
    const bool area = scroll_snap::set_area(node, inputs.area);
    const bool margin = scroll_snap::set_scroll_margin(node, inputs.margin);
    const bool padding = scroll_snap::set_scroll_padding(node, inputs.padding);
    return container || area || margin || padding;
}

} // namespace tessera::ui::style_apply

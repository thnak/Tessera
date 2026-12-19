// SPDX-License-Identifier: MIT

#include "paint_properties.hpp"
#include "paint_text_rules.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/properties/text_decoration.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <optional>
#include <string>

namespace tessera::ui::paint::detail {
namespace {

// 1/16 em at the default size is one pixel; larger text gets proportionally thicker rules.
constexpr float kAutoThicknessEm = 1.0f / 16.0f;
// The underline sits this fraction of the descent below the baseline (at least one pixel); the
// line-through crosses this many ems above it; the overline touches the ascent.
constexpr float kUnderlineDescentFraction = 0.4f;
constexpr float kStrikeHeightEm = 0.3f;

bool is_current_color(std::string_view value) {
    constexpr std::string_view kWord = "currentcolor";
    if (value.size() < kWord.size()) {
        return false;
    }
    for (std::size_t i = 0; i + kWord.size() <= value.size(); ++i) {
        bool same = true;
        for (std::size_t j = 0; j < kWord.size() && same; ++j) {
            same = tessera::detail::ascii_lower(value[i + j]) == kWord[j];
        }
        if (same) {
            return true;
        }
    }
    return false;
}

} // namespace

TextRuleStyle resolve_text_rules(const style::ComputedStyle& computed,
                                 const text::TextStyle& text_style, const rhi::Color& text_color,
                                 float opacity) {
    TextRuleStyle rules;
    rules.lines = text_style.decoration_lines;
    rules.thickness = text_style.decoration_thickness;
    rules.underline_offset = text_style.decoration_underline_offset;
    rules.color = text_color;
    if (rules.lines == 0) {
        return rules;
    }
    if (!computed.typed_color(style::PropertyId::TextDecorationColor)) {
        const auto declared = computed.keyword_or_raw(style::PropertyId::TextDecorationColor);
        if (declared == nullptr || is_current_color(*declared)) {
            return rules;
        }
    }
    if (const std::optional<rhi::Color> explicit_color =
            color_value(computed, "text-decoration-color", text_color)) {
        rules.color = *explicit_color;
        rules.color.a *= opacity;
    }
    return rules;
}

void emit_text_rules(const TextRuleStyle& rules, const text::FontMetrics& metrics, float font_size,
                     float left, float right, float baseline_y, PaintSink& sink) {
    if (rules.lines == 0 || rules.color.a <= 0.0f) {
        return;
    }
    const float x0 = std::round(left);
    const float x1 = std::round(right);
    if (x1 <= x0) {
        return;
    }
    const float thickness = rules.thickness > 0.0f
                                ? rules.thickness
                                : std::max(1.0f, std::round(font_size * kAutoThicknessEm));
    const auto draw = [&](float top) {
        sink.fill_rect({x0, std::round(top), x1 - x0, thickness}, rules.color);
    };
    if ((rules.lines & style::kDecorationOverline) != 0) {
        draw(baseline_y - metrics.ascent);
    }
    if ((rules.lines & style::kDecorationLineThrough) != 0) {
        draw(baseline_y - font_size * kStrikeHeightEm - thickness * 0.5f);
    }
    if ((rules.lines & style::kDecorationUnderline) != 0) {
        // `text-underline-offset` moves the rule below the baseline from where the font puts it; a
        // negative offset pulls it up (overlapping the descenders), as in CSS. `auto` keeps the
        // font-derived position, which is the same "at least one pixel below the baseline" rule.
        const float font_offset = std::max(1.0f, metrics.descent * kUnderlineDescentFraction);
        const float offset = rules.underline_offset == style::kUnderlineOffsetAuto
                                 ? font_offset
                                 : font_offset + rules.underline_offset;
        draw(baseline_y + offset);
    }
}

} // namespace tessera::ui::paint::detail

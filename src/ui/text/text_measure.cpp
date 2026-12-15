// SPDX-License-Identifier: MIT

#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/font_feature_values.hpp"
#include "tessera/ui/style/parse_counters.hpp"
#include "tessera/ui/style/text_decoration.hpp"
#include "tessera/ui/text/font_metrics.hpp"
#include "tessera/ui/text/text_layout.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "text_wrap.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::ui::text {

using tessera::detail::lower;
using tessera::detail::parse_number;
namespace {

std::string trim(std::string_view value) {
    return std::string(tessera::detail::trim(value));
}

bool parse_number(std::string_view text, float& value) {
    tessera::ui::style::count_parse(tessera::ui::style::ParseKind::Number);
    const std::string token = trim(text);
    if (token.empty()) {
        return false;
    }
    char* end = nullptr;
    const float parsed = std::strtof(token.c_str(), &end);
    if (end == nullptr || *end != '\0' || !std::isfinite(parsed)) {
        return false;
    }
    value = parsed;
    return true;
}

// CSS `white-space` keyword to the mode the wrap understands (docs/design/text.md section 6).
// `nowrap` keeps one line but collapses runs, `pre` keeps one literal line, and `pre-line` maps to
// Normal because the paragraph split already honors hard newlines. Unknown values stay tolerant
// like the rest of the parser.
WhiteSpace parse_white_space(std::string_view value) {
    const std::string token = lower(trim(value));
    if (token == "nowrap") {
        return WhiteSpace::NoWrap;
    }
    if (token == "pre") {
        return WhiteSpace::Pre;
    }
    if (token == "pre-wrap") {
        return WhiteSpace::PreWrap;
    }
    if (token == "break-spaces") {
        return WhiteSpace::BreakSpaces;
    }
    return WhiteSpace::Normal;
}

// CSS `text-overflow` (docs/design/text.md section 6.3). The registry rejects the two-value
// `<overflow> <side>` form, so a computed value is one keyword (or a keyword the parser did not
// understand, which stays tolerant like `white-space`). Only `ellipsis` opts into paint-time
// truncation; everything else is `clip`.
TextOverflow parse_text_overflow(std::string_view value) {
    return lower(trim(value)) == "ellipsis" ? TextOverflow::Ellipsis : TextOverflow::Clip;
}

// CSS `text-transform` keyword to the V1 ASCII mapping (docs/design/text.md section 6.5). `none`,
// an unsupported keyword (`full-width`, `math-auto`, ...) and garbage all stay `None`, like the
// other tolerant computed-value readers here.
TextTransform parse_text_transform(std::string_view value) {
    const std::string token = lower(trim(value));
    if (token == "uppercase") {
        return TextTransform::Uppercase;
    }
    if (token == "lowercase") {
        return TextTransform::Lowercase;
    }
    if (token == "capitalize") {
        return TextTransform::Capitalize;
    }
    return TextTransform::None;
}

float parse_length(std::string_view value, float relative_to) {
    tessera::ui::style::count_parse(tessera::ui::style::ParseKind::Length);
    const std::string token = lower(trim(value));
    if (token.empty() || token == "normal") {
        return 0.0f;
    }
    if (token.back() == '%') {
        float percent = 0.0f;
        if (!parse_number(std::string_view(token).substr(0, token.size() - 1), percent)) {
            return 0.0f;
        }
        return relative_to * percent / 100.0f;
    }
    if (token.size() > 2 && token.substr(token.size() - 2) == "px") {
        float pixels = 0.0f;
        return parse_number(std::string_view(token).substr(0, token.size() - 2), pixels) ? pixels
                                                                                         : 0.0f;
    }
    if (token.size() > 3 && token.substr(token.size() - 3) == "rem") {
        float rems = 0.0f;
        return parse_number(std::string_view(token).substr(0, token.size() - 3), rems)
                   ? rems * relative_to
                   : 0.0f;
    }
    if (token.size() > 2 && token.substr(token.size() - 2) == "em") {
        float ems = 0.0f;
        return parse_number(std::string_view(token).substr(0, token.size() - 2), ems)
                   ? ems * relative_to
                   : 0.0f;
    }
    float number = 0.0f;
    return parse_number(token, number) ? number : 0.0f;
}

// The line-breaking properties (docs/design/text-line-flow.md). Unknown keywords stay tolerant
// like `white-space`; the declaration validator already rejected them.
// A typed scalar keyword, or the raw text when the value is a hole/hand-built style (ADR-085 slice
// 4). The typed spelling is already lower-case, so no lower/trim allocation is needed on that path.
std::string_view keyword_view(const style::ComputedStyle& computed, style::PropertyId id,
                              const char* name) {
    const std::string_view typed = computed.typed_keyword(id);
    if (!typed.empty()) {
        return typed;
    }
    const auto text = computed.find(name);
    return text != nullptr ? std::string_view(*text) : std::string_view();
}

bool keyword_is(const style::ComputedStyle& computed, style::PropertyId id, const char* name,
                std::string_view keyword) {
    const std::string_view typed = computed.typed_keyword(id);
    if (!typed.empty()) {
        return typed == keyword;
    }
    const auto text = computed.find(name);
    return text != nullptr && lower(trim(*text)) == keyword;
}

void parse_text_flow(const style::ComputedStyle& computed, float font_size, TextStyle& result) {
    if (computed.find(style::PropertyId::WhiteSpaceCollapse) != nullptr) {
        result.white_space_collapse = keyword_is(computed, style::PropertyId::WhiteSpaceCollapse,
                                                 "white-space-collapse", "preserve")
                                          ? WhiteSpaceCollapse::Preserve
                                          : WhiteSpaceCollapse::Collapse;
    }
    if (computed.find(style::PropertyId::OverflowWrap) != nullptr) {
        result.overflow_wrap =
            keyword_is(computed, style::PropertyId::OverflowWrap, "overflow-wrap", "normal")
                ? OverflowWrap::Normal
                : OverflowWrap::Break;
    }
    if (computed.find(style::PropertyId::WordBreak) != nullptr) {
        const bool break_all =
            keyword_is(computed, style::PropertyId::WordBreak, "word-break", "break-all");
        const bool break_word =
            keyword_is(computed, style::PropertyId::WordBreak, "word-break", "break-word");
        result.word_break = break_all ? WordBreak::BreakAll : WordBreak::Normal;
        if (break_word) {
            result.overflow_wrap = OverflowWrap::Break;
        }
    }
    if (computed.find(style::PropertyId::TextWrap) != nullptr) {
        result.text_wrap_balance =
            keyword_is(computed, style::PropertyId::TextWrap, "text-wrap", "balance");
        if (keyword_is(computed, style::PropertyId::TextWrap, "text-wrap", "nowrap")) {
            if (result.white_space == WhiteSpace::Normal) {
                result.white_space = WhiteSpace::NoWrap;
            } else if (white_space_wraps(result.white_space)) {
                result.white_space = WhiteSpace::Pre;
            }
        }
    }
    if (const auto typed = computed.effective_typed(style::PropertyId::TextIndent)) {
        if (typed->tag == style::ValueTag::Length && typed->unit == style::Unit::Px) {
            result.text_indent = typed->as_float();
        } else if (typed->tag == style::ValueTag::Number) {
            result.text_indent = typed->as_float();
        } // a percentage is of the containing block's width, which a text style does not know
    } else if (const auto indent = computed.find(style::PropertyId::TextIndent)) {
        const std::string token = lower(trim(*indent));
        result.text_indent =
            token.find('%') == std::string::npos ? parse_length(token, font_size) : 0.0f;
    }
    if (const auto typed = computed.effective_typed(style::PropertyId::LineClamp)) {
        if (typed->tag == style::ValueTag::Number && typed->as_float() >= 1.0f) {
            result.max_lines = static_cast<std::uint16_t>(std::min(typed->as_float(), 65535.0f));
        }
    } else if (const auto clamp = computed.find(style::PropertyId::LineClamp)) {
        float lines = 0.0f;
        if (parse_number(*clamp, lines) && lines >= 1.0f) {
            result.max_lines = static_cast<std::uint16_t>(std::min(lines, 65535.0f));
        }
    }
}

} // namespace

std::size_t word_separator_count(std::string_view run) noexcept {
    std::size_t count = 0;
    for (const char c : run) {
        // V1 widens the ASCII space only. A tab is not a word separator (CSS leaves its spacing
        // undefined), a hard line break splits the paragraph, and a non-ASCII separator keeps its
        // font advance.
        if (c == ' ') {
            ++count;
        }
    }
    return count;
}

namespace {

// The OpenType feature set of a computed style. Kept separate so the `@font-feature-values` path
// can re-resolve aliases without re-parsing the other ~15 longhands.
FontFeaturesId parse_features(const style::ComputedStyle& computed,
                              const style::FontFeatureValuesTable* font_feature_values,
                              bool letter_spaced) {
    const auto value_of = [&](std::string_view name) {
        const auto found = computed.find(name);
        return found != nullptr ? std::string_view(*found) : std::string_view();
    };
    const auto family = computed.find(style::PropertyId::FontFamily);
    return intern_font_features(parse_font_features(
        FontVariantValues{value_of("font-variant-ligatures"), value_of("font-variant-numeric"),
                          value_of("font-variant-caps"), value_of("font-variant-east-asian"),
                          value_of("font-variant-position"), value_of("font-variant-alternates"),
                          value_of("font-feature-settings"), value_of("font-kerning"),
                          letter_spaced},
        font_feature_values, family != nullptr ? std::string_view(*family) : std::string_view()));
}

TextStyle parse_text_style(const style::ComputedStyle& computed,
                           const style::FontFeatureValuesTable* font_feature_values) {
    TextStyle result;
    if (const auto typed = computed.effective_typed(style::PropertyId::FontSize)) {
        if (typed->tag == style::ValueTag::Length && typed->unit == style::Unit::Px) {
            if (typed->as_float() > 0.0f) {
                result.font_size = typed->as_float();
            }
        } else if (typed->tag == style::ValueTag::Number && typed->as_float() > 0.0f) {
            result.font_size = typed->as_float();
        }
    } else if (const auto size = computed.find(style::PropertyId::FontSize)) {
        const float parsed = parse_length(*size, 16.0f);
        if (parsed > 0.0f) {
            result.font_size = parsed;
        }
    }
    if (const auto typed = computed.effective_typed(style::PropertyId::LineHeight)) {
        if (typed->tag == style::ValueTag::Length && typed->unit == style::Unit::Px) {
            result.line_height = typed->as_float();
        } else if (typed->tag == style::ValueTag::Percent) {
            result.line_height = result.font_size * typed->as_float() / 100.0f;
        } else if (typed->tag == style::ValueTag::Number) {
            result.line_height = typed->as_float() * result.font_size;
        } // keyword `normal` keeps the default line height
    } else if (const auto line_height = computed.find(style::PropertyId::LineHeight)) {
        const std::string value = lower(trim(*line_height));
        if (value != "normal") {
            if (!value.empty() && value.back() == '%') {
                result.line_height = parse_length(value, result.font_size);
            } else {
                float number = 0.0f;
                if (parse_number(value, number)) {
                    result.line_height = number * result.font_size;
                } else {
                    result.line_height = parse_length(value, result.font_size);
                }
            }
        }
    }
    if (const auto typed = computed.effective_typed(style::PropertyId::LetterSpacing)) {
        if (typed->tag == style::ValueTag::Length && typed->unit == style::Unit::Px) {
            result.letter_spacing = typed->as_float();
        } else if (typed->tag == style::ValueTag::Percent) {
            result.letter_spacing = result.font_size * typed->as_float() / 100.0f;
        } else if (typed->tag == style::ValueTag::Number) {
            result.letter_spacing = typed->as_float();
        }
    } else if (const auto spacing = computed.find(style::PropertyId::LetterSpacing)) {
        result.letter_spacing = parse_length(*spacing, result.font_size);
    }
    if (const auto typed = computed.effective_typed(style::PropertyId::WordSpacing)) {
        float parsed = 0.0f;
        if (typed->tag == style::ValueTag::Length && typed->unit == style::Unit::Px) {
            parsed = typed->as_float();
        } else if (typed->tag == style::ValueTag::Percent) {
            parsed = result.font_size * typed->as_float() / 100.0f;
        } else if (typed->tag == style::ValueTag::Number) {
            parsed = typed->as_float();
        }
        if (parsed > 0.0f) {
            result.word_spacing = parsed;
        }
    } else if (const auto spacing = computed.find(style::PropertyId::WordSpacing)) {
        // CSS `normal`, an unsupported keyword and a negative length all mean "no extra advance".
        // The computed font size is the base for the font-relative forms, like `letter-spacing`.
        const float parsed = parse_length(*spacing, result.font_size);
        if (parsed > 0.0f) {
            result.word_spacing = parsed;
        }
    }
    if (const auto typed = computed.effective_typed(style::PropertyId::FontWeight)) {
        if (typed->tag == style::ValueTag::Number) {
            result.font_weight = static_cast<int>(typed->as_float());
        } else if (typed->tag == style::ValueTag::Integer) {
            result.font_weight = static_cast<int>(static_cast<std::int32_t>(typed->payload));
        } // keyword values keep the 400 default
    } else if (const auto weight = computed.find(style::PropertyId::FontWeight)) {
        float number = 0.0f;
        if (parse_number(*weight, number)) {
            result.font_weight = static_cast<int>(number);
        }
    }
    result.italic = keyword_is(computed, style::PropertyId::FontStyle, "font-style", "italic");
    result.features = parse_features(computed, font_feature_values, result.letter_spacing != 0.0f);
    if (const auto white_space = computed.find(style::PropertyId::WhiteSpace)) {
        const std::string_view typed =
            keyword_view(computed, style::PropertyId::WhiteSpace, "white-space");
        result.white_space = parse_white_space(typed);
    }
    parse_text_flow(computed, result.font_size, result);
    result.text_transform = parse_text_transform(
        keyword_view(computed, style::PropertyId::TextTransform, "text-transform"));
    result.text_overflow = parse_text_overflow(
        keyword_view(computed, style::PropertyId::TextOverflow, "text-overflow"));
    if (const auto line = computed.find(style::PropertyId::TextDecorationLine)) {
        const std::string_view typed =
            keyword_view(computed, style::PropertyId::TextDecorationLine, "text-decoration-line");
        result.decoration_lines = style::parse_text_decoration_line(typed).value_or(0);
        (void)line;
    }
    if (const auto offset = computed.find(style::PropertyId::TextUnderlineOffset)) {
        result.decoration_underline_offset =
            style::text_underline_offset(*offset, result.font_size);
    }
    if (const auto thickness = computed.find(style::PropertyId::TextDecorationThickness)) {
        result.decoration_thickness =
            style::text_decoration_thickness(*thickness, result.font_size);
    }
    if (const auto align = computed.find(style::PropertyId::VerticalAlign)) {
        result.baseline_shift = style::vertical_align_shift(*align, result.font_size);
    }
    return result;
}

} // namespace

// Parsed once per shared style: the layout measure and the paint pass both ask for it per node, and
// thousands of nodes share a handful of styles (the interner), so the 15 lookups and the feature
// intern happen once per distinct style instead of once per node per read.
//
// The derived slot is keyed on the style alone, so the cached value never contains an alias
// resolved against a particular `@font-feature-values` table: two styles that differ only by such a
// resolution cannot collide, because the table-dependent answer is not stored. Only a style that
// actually sets `font-variant-alternates` pays the extra feature parse when a non-empty table is
// supplied; every other style returns the cached value unchanged (issue #1031 part 2).
TextStyle text_style_from(const style::ComputedStyle& computed,
                          const style::FontFeatureValuesTable* font_feature_values) {
    TextStyle result = computed.derived<TextStyle>(
        style::ComputedStyle::DerivedSlot::TextStyle,
        [](const style::ComputedStyle& style) { return parse_text_style(style, nullptr); });
    if (font_feature_values == nullptr || font_feature_values->empty() ||
        computed.find(style::PropertyId::FontVariantAlternates) == nullptr) {
        return result;
    }
    result.features = parse_features(computed, font_feature_values, result.letter_spacing != 0.0f);
    return result;
}

StubTextMeasurer::StubTextMeasurer(std::shared_ptr<const FontMetricsProvider> metrics_provider)
    : metrics_provider_(metrics_provider != nullptr ? std::move(metrics_provider)
                                                    : std::make_shared<StubFontMetricsProvider>()) {
}

// Line boxes come from the shared greedy wrap in text_wrap.cpp; this entry point only selects the
// deterministic stub advance and the break engine the build carries.
TextLayout layout_text(std::string_view text, const TextStyle& style, const FontMetrics& metrics,
                       const TextConstraints& constraints) {
    return layout_text_with_breaks(text, style, metrics, constraints, active_backend());
}

TextMetrics StubTextMeasurer::measure(std::string_view text, const TextStyle& style,
                                      const TextConstraints& constraints) const {
    if (text.empty()) {
        return {};
    }

    const FontMetrics font_metrics = metrics_provider_->metrics(style);
    const TextLayout layout = layout_text(text, style, font_metrics, constraints);
    return TextMetrics{layout.width, layout.height, layout.baseline,
                       static_cast<int>(layout.lines.size())};
}

TextLayout layout_text_measured(std::string_view text, const TextStyle& style,
                                const FontMetrics& metrics, const TextConstraints& constraints,
                                TextAdvanceMeasure measure, const void* user) {
    if (text.empty() || measure == nullptr) {
        return {};
    }
    return layout_text_with_breaks(text, style, metrics, constraints, active_backend(), measure,
                                   user);
}

} // namespace tessera::ui::text

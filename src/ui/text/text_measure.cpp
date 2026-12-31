// SPDX-License-Identifier: MIT

#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/keyword.hpp"
#include "tessera/ui/style/computed/text_decoration.hpp"
#include "tessera/ui/style/text/font_feature_values.hpp"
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
namespace {

// `rem` is the root font size, a constant in this engine as in layout and `font-size`.
constexpr float kRootFontSize = 16.0f;

std::string trim(std::string_view value) {
    return std::string(tessera::detail::trim(value));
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

bool keyword_is(const style::ComputedStyle& computed, style::PropertyId id,
                style::KeywordRef keyword) {
    return computed.keyword(id) == keyword.id;
}

void parse_text_flow(const style::ComputedStyle& computed, float font_size, TextStyle& result) {
    // The fields below already default to the CSS initials; every keyword rule runs against the
    // effective typed value or the raw fallback, so an absent property leaves the initial in
    // place (ADR-085 slice 7f: no text parse on the read path).
    result.white_space_collapse =
        keyword_is(computed, style::PropertyId::WhiteSpaceCollapse, "preserve")
            ? WhiteSpaceCollapse::Preserve
            : WhiteSpaceCollapse::Collapse;
    result.overflow_wrap =
        keyword_is(computed, style::PropertyId::OverflowWrap, "normal")     ? OverflowWrap::Normal
        : keyword_is(computed, style::PropertyId::OverflowWrap, "anywhere") ? OverflowWrap::Anywhere
                                                                            : OverflowWrap::Break;
    {
        const bool break_all = keyword_is(computed, style::PropertyId::WordBreak, "break-all");
        const bool break_word = keyword_is(computed, style::PropertyId::WordBreak, "break-word");
        result.word_break = break_all ? WordBreak::BreakAll : WordBreak::Normal;
        if (break_word) {
            result.overflow_wrap = OverflowWrap::Anywhere;
        }
    }
    result.text_wrap_balance = keyword_is(computed, style::PropertyId::TextWrap, "balance");
    if (keyword_is(computed, style::PropertyId::TextWrap, "nowrap")) {
        if (result.white_space == WhiteSpace::Normal) {
            result.white_space = WhiteSpace::NoWrap;
        } else if (white_space_wraps(result.white_space)) {
            result.white_space = WhiteSpace::Pre;
        }
    }
    if (const auto typed = computed.effective_typed(style::PropertyId::TextIndent)) {
        if (typed->tag == style::ValueTag::Length) {
            switch (typed->unit) {
            case style::Unit::Px:
                result.text_indent = typed->as_float();
                break;
            case style::Unit::Em:
                result.text_indent = typed->as_float() * font_size;
                break;
            case style::Unit::Rem:
                result.text_indent = typed->as_float() * kRootFontSize;
                break;
            default:
                break;
            }
        } else if (typed->tag == style::ValueTag::Number) {
            result.text_indent = typed->as_float();
        } // a percentage is of the containing block's width, which a text style does not know
    }
    if (const auto typed = computed.effective_typed(style::PropertyId::LineClamp)) {
        if (typed->tag == style::ValueTag::Number && typed->as_float() >= 1.0f) {
            result.max_lines = static_cast<std::uint16_t>(std::min(typed->as_float(), 65535.0f));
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
        const style::PropertyId id = style::property_id(name);
        if (id == style::PropertyId::Count) {
            return std::string_view();
        }
        const style::StyleValue found = computed.keyword_or_raw(id);
        return found != nullptr ? std::string_view(*found) : std::string_view();
    };
    const style::StyleValue family = computed.keyword_or_raw(style::PropertyId::FontFamily);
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
    }
    if (const auto typed = computed.effective_typed(style::PropertyId::LineHeight)) {
        if (typed->tag == style::ValueTag::Length) {
            switch (typed->unit) {
            case style::Unit::Px:
                result.line_height = typed->as_float();
                break;
            case style::Unit::Em:
                result.line_height = typed->as_float() * result.font_size;
                break;
            case style::Unit::Rem:
                result.line_height = typed->as_float() * kRootFontSize;
                break;
            default:
                break;
            }
        } else if (typed->tag == style::ValueTag::Percent) {
            result.line_height = result.font_size * typed->as_float() / 100.0f;
        } else if (typed->tag == style::ValueTag::Number) {
            result.line_height = typed->as_float() * result.font_size;
        } // keyword `normal` keeps the default line height
    }
    if (const auto typed = computed.effective_typed(style::PropertyId::LetterSpacing)) {
        if (typed->tag == style::ValueTag::Length) {
            switch (typed->unit) {
            case style::Unit::Px:
                result.letter_spacing = typed->as_float();
                break;
            case style::Unit::Em:
                result.letter_spacing = typed->as_float() * result.font_size;
                break;
            case style::Unit::Rem:
                result.letter_spacing = typed->as_float() * kRootFontSize;
                break;
            default:
                break;
            }
        } else if (typed->tag == style::ValueTag::Percent) {
            result.letter_spacing = result.font_size * typed->as_float() / 100.0f;
        } else if (typed->tag == style::ValueTag::Number) {
            result.letter_spacing = typed->as_float();
        }
    }
    if (const auto typed = computed.effective_typed(style::PropertyId::WordSpacing)) {
        float parsed = 0.0f;
        if (typed->tag == style::ValueTag::Length) {
            switch (typed->unit) {
            case style::Unit::Px:
                parsed = typed->as_float();
                break;
            case style::Unit::Em:
                parsed = typed->as_float() * result.font_size;
                break;
            case style::Unit::Rem:
                parsed = typed->as_float() * kRootFontSize;
                break;
            default:
                break;
            }
        } else if (typed->tag == style::ValueTag::Percent) {
            parsed = result.font_size * typed->as_float() / 100.0f;
        } else if (typed->tag == style::ValueTag::Number) {
            parsed = typed->as_float();
        }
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
    }
    result.italic = keyword_is(computed, style::PropertyId::FontStyle, "italic");
    if (const style::StyleValue family = computed.keyword_or_raw(style::PropertyId::FontFamily);
        family != nullptr) {
        result.font_family = intern_font_families(std::string_view(*family));
    }
    result.features = parse_features(computed, font_feature_values, result.letter_spacing != 0.0f);
    if (computed.keyword_or_raw(style::PropertyId::WhiteSpace) != nullptr) {
        const std::string_view typed =
            keyword_view(computed, style::PropertyId::WhiteSpace, "white-space");
        result.white_space = parse_white_space(typed);
    }
    parse_text_flow(computed, result.font_size, result);
    result.text_transform = parse_text_transform(
        keyword_view(computed, style::PropertyId::TextTransform, "text-transform"));
    result.text_overflow = parse_text_overflow(
        keyword_view(computed, style::PropertyId::TextOverflow, "text-overflow"));
    if (computed.keyword_or_raw(style::PropertyId::TextDecorationLine) != nullptr) {
        const std::string_view typed =
            keyword_view(computed, style::PropertyId::TextDecorationLine, "text-decoration-line");
        result.decoration_lines = style::parse_text_decoration_line(typed).value_or(0);
    }
    if (const std::string offset = computed.value_text(style::PropertyId::TextUnderlineOffset);
        !offset.empty()) {
        result.decoration_underline_offset = style::text_underline_offset(offset, result.font_size);
    }
    if (const std::string thickness =
            computed.value_text(style::PropertyId::TextDecorationThickness);
        !thickness.empty()) {
        result.decoration_thickness = style::text_decoration_thickness(thickness, result.font_size);
    }
    if (const auto typed = style::vertical_align_shift_typed(computed, result.font_size)) {
        result.baseline_shift = *typed;
    } else if (const std::string align = computed.value_text(style::PropertyId::VerticalAlign);
               !align.empty()) {
        result.baseline_shift = style::vertical_align_shift(align, result.font_size);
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
        computed.keyword_or_raw(style::PropertyId::FontVariantAlternates) == nullptr) {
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

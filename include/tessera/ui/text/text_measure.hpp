// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/text/font_family.hpp"
#include "tessera/ui/text/font_features.hpp"
#include "tessera/ui/text/size_runs.hpp"
#include "tessera/ui/text/text_feature_runs.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <string_view>

namespace tessera::ui::text {

class FontMetricsProvider;

// CSS `white-space` modes this release measures, wraps, and paints (docs/design/text.md section 6).
//
// The wrap places one UAX #14 segment per line unit; the mode decides what a collapsible
// whitespace run between two units means, whether a line may break, and whether line edges trim:
//   * Normal      - interior runs collapse to one space advance; lines wrap and both edges trim.
//   * NoWrap      - interior runs collapse the same way, but the whole text stays one line whose
//                   edges trim (CSS `nowrap`).
//   * Pre         - runs and hard newlines are preserved literally on one line (CSS `pre`).
//   * PreWrap     - runs advance their literal width, including a paragraph's edge runs; lines
//                   wrap, spaces at a soft wrap hang, and a hard newline starts a new line.
//   * BreakSpaces - runs are preserved; lines wrap, and every preserved space is its own line
//                   unit, so a line may start, end, or consist only of spaces.
//
// `pre` parses to Pre and `pre-line` to Normal: the paragraph split already keeps hard newlines, so
// collapsing is the only observable part of pre-line (docs/design/text.md section 6.1).
enum class WhiteSpace : std::uint8_t {
    Normal,
    NoWrap,
    Pre,
    PreWrap,
    BreakSpaces,
};

// True when the mode wraps long lines at TextConstraints::max_width (NoWrap and Pre are single
// line).
[[nodiscard]] constexpr bool white_space_wraps(WhiteSpace mode) {
    return mode != WhiteSpace::NoWrap && mode != WhiteSpace::Pre;
}

// True when an interior collapsible run measures (and paints) as one space advance.
[[nodiscard]] constexpr bool white_space_collapses(WhiteSpace mode) {
    return mode == WhiteSpace::Normal || mode == WhiteSpace::NoWrap;
}

// True when a line trims collapsible whitespace at both edges. NoWrap is one line, so the same rule
// trims its two edges.
[[nodiscard]] constexpr bool white_space_trims_edges(WhiteSpace mode) {
    return mode == WhiteSpace::Normal || mode == WhiteSpace::NoWrap || mode == WhiteSpace::PreWrap;
}

// True when each preserved space is its own line unit (CSS break-spaces).
[[nodiscard]] constexpr bool white_space_breaks_after_spaces(WhiteSpace mode) {
    return mode == WhiteSpace::BreakSpaces;
}

// CSS `white-space-collapse` (CSS Text 4): what a collapsible whitespace run does.
//   * Collapse - runs collapse to one space advance and a line's edges trim (the initial value,
//     and the behaviour every `white-space` mode above already has).
//   * Preserve - runs are preserved verbatim and line edges keep their spaces (a line may still
//     wrap at a preserved space). Only the two collapsing modes can take it: `pre`, `pre-wrap`
//     and `break-spaces` already preserve, so the property is a no-op for them.
enum class WhiteSpaceCollapse : std::uint8_t {
    Collapse,
    Preserve,
};

// CSS `text-overflow`, paint-side only (docs/design/text.md section 6.3). The property never
// changes measurement, line boxes or baselines: every mode lays out exactly as it does with Clip.
//   * Clip     - paint the laid-out line verbatim, even when it is wider than its content box.
//   * Ellipsis - when the laid-out line does not fit, paint the longest cluster-aligned prefix plus
//                one U+2026 that still fits the content box (the layout is unchanged).
enum class TextOverflow : std::uint8_t {
    Clip,
    Ellipsis,
};

// CSS `text-transform` (docs/design/text.md section 6.5). V1 is a byte-preserving ASCII mapping, so
// every offset computed on the original text still addresses the transformed run: `A-Z`/`a-z` only,
// one byte to one byte, and non-ASCII bytes are copied unchanged. Full Unicode/ICU casing (and the
// locale-sensitive Turkic forms) is a later slice. It changes the measured glyphs, so it is part of
// both cache keys and the layout signature.
enum class TextTransform : std::uint8_t {
    None,
    Uppercase,
    Lowercase,
    Capitalize,
};

// How much wider than its line a run may measure and still fit. Layout sizes a box to its widest
// line, and the width comes back from box arithmetic a few ulps short; without the slack paint
// would re-wrap the same text mid-word. Browsers keep layout in units of 1/64 px.
inline constexpr float kTextFitSlack = 1.0f / 64.0f;

// CSS `overflow-wrap`: Break and Anywhere split a word wider than its line at the last code point
// that fits, Normal lets the word overflow on a line of its own. The two splitting modes differ
// only in the min-content width a flex row may shrink an item to: Break (`break-word`) keeps the
// longest word, Anywhere does not. Break is the default and the value 0, because Tessera has always
// split an over-long word (docs/design/text-line-flow.md).
enum class OverflowWrap : std::uint8_t {
    Break,
    Normal,
    Anywhere,
};

// CSS `word-break`: BreakAll makes every code point boundary a line break opportunity. `keep-all`
// and `break-word` are not distinct modes (the latter is `overflow-wrap: anywhere`).
enum class WordBreak : std::uint8_t {
    Normal,
    BreakAll,
};

struct TextStyle {
    float font_size = 16.0f;
    float line_height = 0.0f;
    float letter_spacing = 0.0f;
    // CSS `word-spacing`: extra advance added to every word separator the layout paints — V1 counts
    // the ASCII space (U+0020) left after white-space processing. It is additive to the space's
    // glyph advance and never widens a trimmed edge space, a hard line break, a tab, or a non-ASCII
    // word separator. `normal` (and any invalid or negative computed value) maps to 0. It changes
    // line boxes, so it is part of both cache keys.
    float word_spacing = 0.0f;
    int font_weight = 400;
    // Interned OpenType feature set from font-variant-ligatures, font-variant-numeric and
    // font-feature-settings (docs/design/text.md section 3.1). The shaper applies it, so it changes
    // glyph choice and advances and is part of every cache key. A 4-byte handle, not the list:
    // TextDraw and DrawTextOp carry it and sizeof(PaintOp) is budgeted.
    FontFeaturesId features{};
    // Inline-span font-size runs of this paragraph (docs/design/inline-size-runs.md). The wrap
    // measures each run at font_size * scale; paint draws the slices of a run at that size. Part of
    // every cache key because it changes advances and line breaks.
    TextSizeRunsId size_runs{};
    // Per-span OpenType feature runs of this paragraph (issue #1031): a `<span>` whose
    // font-variant-* or font-feature-settings differ from the paragraph's. The wrap measures each
    // run's bytes with the run's features and paint draws its slices with them, so a span's glyph
    // choice and advances match. Part of every cache key because it changes advances and line
    // breaks. Id 0 means the whole paragraph uses `features`.
    TextFeatureRunsId feature_runs{};
    // Inline-start box of the first line, in px (docs/design/list-style-inside.md): the wrap starts
    // the first line of the text this far from the line origin and measures it as part of that
    // line, so `list-style-position: inside` can flow a marker into the text. Zero is no box. Not
    // read from a computed style: the list-item marker is the only source. It changes line breaks,
    // so it is part of every cache key and the layout signature.
    float first_line_indent = 0.0f;
    // CSS `text-indent` in px (first line only; a negative value hangs it). Added to the
    // list-marker box above, never read from `first_line_indent`, so the two sources cannot
    // overwrite each other. Percentages are not supported and compute to 0.
    float text_indent = 0.0f;
    // The one-byte flags and enums sit together after the floats so the four-byte handles above
    // pack the tail exactly: TextStyle stays one cache line (RetainedStyle is one 64-byte group,
    // docs/design/node-cache-line-groups.md). Adding a field here is a budget decision.
    bool italic = false;
    OverflowWrap overflow_wrap = OverflowWrap::Break;
    WordBreak word_break = WordBreak::Normal;
    // CSS `text-wrap: balance`: re-wraps a 2 to 6 line paragraph at the narrowest width that keeps
    // its line count. `pretty` and `stable` behave as `wrap`; `nowrap` is folded into white_space.
    bool text_wrap_balance = false;
    // CSS `white-space-collapse`: `preserve` keeps a run's edge blanks (the leading blank of an
    // inline piece such as a bold run or a search hit, which collapsing would trim away at its
    // line edge; issue #1252). It changes advances and line breaks, so it rides `flow_key`.
    WhiteSpaceCollapse white_space_collapse = WhiteSpaceCollapse::Collapse;
    // The fields above that change line breaks (white_space itself rides the cache key beside
    // them), as one word for the cache keys.
    [[nodiscard]] constexpr std::uint64_t flow_key() const {
        return static_cast<std::uint64_t>(overflow_wrap) |
               (static_cast<std::uint64_t>(word_break) << 2U) |
               (static_cast<std::uint64_t>(text_wrap_balance) << 3U) |
               (static_cast<std::uint64_t>(max_lines) << 4U) |
               (static_cast<std::uint64_t>(white_space_collapse) << 20U);
    }
    WhiteSpace white_space = WhiteSpace::Normal;
    TextTransform text_transform = TextTransform::None;
    // Paint-only: the measure cache key deliberately omits it, because it changes no glyph advance.
    TextOverflow text_overflow = TextOverflow::Clip;
    // Paint-only, like `text_overflow` (docs/design/text-decoration.md): neither changes a glyph
    // advance, a line box or a baseline, so none is part of a measure or layout cache key.
    //   * decoration_lines: `style::kDecoration*` bits of `text-decoration-line` (0 = none).
    //   * decoration_thickness: px from `text-decoration-thickness`, 0 = derive from the font size.
    //   * baseline_shift: px from `vertical-align`, positive raises the painted run.
    //   * decoration_underline_offset: px below the baseline from `text-underline-offset`, or
    //     `style::kUnderlineOffsetAuto` for `auto`, which derives it from the font's descent.
    std::uint8_t decoration_lines = 0;
    // Interned CSS `font-family` list. It picks the face, so it changes advances, line boxes and
    // glyphs and is part of every cache key. One byte: it fills the padding before `max_lines`.
    FontFamilyId font_family{};
    // CSS `line-clamp`: keep the first N lines (0 = none); the last kept line is marked clamped.
    std::uint16_t max_lines = 0;
    float decoration_thickness = 0.0f;
    float baseline_shift = 0.0f;
    float decoration_underline_offset = -1.0e9f;
};

// The retained layout style group is one cache line (`docs/design/node-cache-line-groups.md`), and
// the field order above packs the one-byte flags between the 4-byte handles and the trailing
// floats to keep the whole style inside it. A new field must fit or the budget is reopened.
static_assert(sizeof(TextStyle) == 64, "TextStyle must stay one cache line");

struct TextConstraints {
    float max_width = std::numeric_limits<float>::infinity();
    bool wrap = true;
};

struct TextMetrics {
    float width = 0.0f;
    float height = 0.0f;
    float baseline = 0.0f;
    int line_count = 0;
};

class TextMeasurer {
public:
    virtual ~TextMeasurer() = default;

    [[nodiscard]] virtual TextMetrics measure(std::string_view text, const TextStyle& style,
                                              const TextConstraints& constraints) const = 0;
};

class StubTextMeasurer final : public TextMeasurer {
public:
    explicit StubTextMeasurer(
        std::shared_ptr<const FontMetricsProvider> metrics_provider = nullptr);

    [[nodiscard]] TextMetrics measure(std::string_view text, const TextStyle& style,
                                      const TextConstraints& constraints) const override;

private:
    std::shared_ptr<const FontMetricsProvider> metrics_provider_;
};

// Builds the text style from a computed style. `font_feature_values` is the compiled sheet's
// `@font-feature-values` table: when given, a named `font-variant-alternates` argument resolves
// against the computed `font-family` (issue #1031); null leaves names unresolved, as before.
TextStyle text_style_from(const style::ComputedStyle& style,
                          const style::FontFeatureValuesTable* font_feature_values = nullptr);

// The one `text-transform` mapping, shared by the layout/measure seams, both `advance`
// implementations, paint emission and hit testing so every path paints the same bytes.
//
// V1 maps ASCII only, 1:1 in bytes (`A-Z`/`a-z`), so a transformed run has exactly the original
// length and every byte offset computed on the source text stays valid; non-ASCII bytes are copied
// unchanged. `Capitalize` uppercases the first ASCII letter of a word, where a word starts at the
// beginning of the run or immediately after an ASCII space, tab or newline; leading digits and
// punctuation are skipped and never transformed. The function is idempotent for Uppercase and
// Lowercase (and for the same Capitalize input), so a seam may safely re-apply it.
[[nodiscard]] std::string apply_text_transform(std::string_view run, TextTransform transform);

// Number of word separators in `run`: V1 counts the ASCII space (U+0020) only, so tabs, hard line
// breaks and non-ASCII word separators (U+00A0 and friends) are not widened. Layout, paint and the
// caches share this one definition so a line's painted advance always sums to its measured width.
[[nodiscard]] std::size_t word_separator_count(std::string_view run) noexcept;

} // namespace tessera::ui::text

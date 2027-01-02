// SPDX-License-Identifier: MIT

#include "tessera/ui/text/bidi.hpp"
#include "tessera/ui/text/text_paint.hpp"
#include "text_wrap.hpp"
#include "text_wrap_segments.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::text {
namespace {

TextLayout finalize_bidi(TextLayout layout, std::string_view text) {
    layout.direction = bidi_paragraph_direction(text);
    bidi_apply_visual_runs(text, layout.direction, layout.lines);
    return layout;
}

// One collapsing single line (CSS `normal` with wrapping disabled, and `nowrap`): leading and
// trailing collapsible runs are trimmed and every interior run measures as one space advance,
// exactly what the wrapped path adds per segment gap. Allocation-free: one measure call per content
// span and one per interior run.
struct CollapsedLine {
    std::size_t begin = 0;
    std::size_t end = 0;
    float width = 0.0f;
};

template<typename Measure>
CollapsedLine measure_collapsed_line(std::string_view text, Measure&& measure) {
    CollapsedLine line;
    const std::size_t size = text.size();
    std::size_t pos = 0;
    while (pos < size && is_collapsible_space(text[pos])) {
        ++pos;
    }
    line.begin = pos;
    line.end = pos;
    while (pos < size) {
        const std::size_t content_begin = pos;
        while (pos < size && !is_collapsible_space(text[pos])) {
            ++pos;
        }
        line.width += measure(text.substr(content_begin, pos - content_begin));
        line.end = pos;
        if (pos >= size) {
            break;
        }
        while (pos < size && is_collapsible_space(text[pos])) {
            ++pos;
        }
        if (pos < size) {
            line.width += measure(" ");
        }
    }
    return line;
}

// The greedy wrap over the mode's line units (docs/design/text.md section 6). One unit is the
// smallest line unit; a unit wider than the constraint is split at the last measured code-point
// prefix that fits, then at the last legal break inside that prefix when one exists.
template<typename Measure>
TextLayout wrap_with(std::string_view text, const TextStyle& style, const FontMetrics& metrics,
                     const TextConstraints& constraints, BreakBackend backend, Measure&& measure) {
    TextLayout result;
    const float line_height = style.line_height > 0.0f
                                  ? style.line_height
                                  : metrics.ascent + metrics.descent + metrics.line_gap;
    // CSS half-leading: an explicit `line-height` adds (or, when smaller than the font's own
    // ascent + descent, removes) the same amount above and below the glyphs. Blink does the sum on
    // whole pixels, which is what puts a glyph on the same row as the browser's: ascent and descent
    // are rounded first, and the half-leading is floored. A 12 px mark in a 14 px line has
    // ascent 12.83, descent 3.52, so the browser's baseline is 13 + floor((14 - 17) / 2) = 11;
    // the fractional sum, 12.83 - 1.17, rounded to 12 at paint, sat a row too low.
    // `normal` keeps the font's own line box, so its baseline is the ascent.
    float baseline = metrics.ascent;
    if (style.line_height > 0.0f) {
        const float ascent = std::round(metrics.ascent);
        const float descent = std::round(metrics.descent);
        baseline = ascent + std::floor((line_height - (ascent + descent)) * 0.5f);
    }
    // `word-spacing` is additive to every separator advance the wrap emits: one per collapsed run
    // (its one painted space), one per preserved space byte (U+0020), and one per space inside a
    // whole-run measure. Trimming already removed the line edges, so a space that is not painted
    // never widens anything, and tabs and hard newlines are never counted (word_separator_count).
    const float word_spacing = style.word_spacing > 0.0f ? style.word_spacing : 0.0f;
    // `text-transform` is applied to the bytes this seam measures, never to the source text: the V1
    // mapping is 1:1 in bytes, so the segment/line ranges computed above still address the original
    // string. Both the callback (HarfBuzz in paint) and the deterministic stub see transformed
    // bytes, which is what makes a painted segment's advance equal what the wrap measured for it.
    // The separator count runs on the transformed run for the same reason (the mapping never
    // touches a space, but counting the measured bytes keeps the rule single-sourced).
    const auto measure_piece = [&](std::string_view run, float scale, FontFeaturesId features) {
        if (style.text_transform == TextTransform::None) {
            return measure(run, scale, features) +
                   word_spacing * static_cast<float>(word_separator_count(run));
        }
        const std::string transformed = apply_text_transform(run, style.text_transform);
        return measure(transformed, scale, features) +
               word_spacing * static_cast<float>(word_separator_count(transformed));
    };
    // Inline-span runs: a run that lies inside `text` is measured piecewise at each span's size
    // (docs/design/inline-size-runs.md) and OpenType features (issue #1031), so the wrap sees the
    // same advances paint draws. A run outside the buffer (the literal " " gap) has no position and
    // takes the paragraph's size and features.
    const std::span<const TextSizeRun> size_runs = resolve_text_size_runs(style.size_runs);
    const std::span<const TextFeatureRun> feature_runs =
        resolve_text_feature_runs(style.feature_runs);
    const auto measure_run = [&](std::string_view run) {
        const char* base = text.data();
        const bool inside = (!size_runs.empty() || !feature_runs.empty()) && run.data() >= base &&
                            run.data() + run.size() <= base + text.size();
        if (!inside) {
            return measure_piece(run, 1.0f, style.features);
        }
        std::size_t position = static_cast<std::size_t>(run.data() - base);
        const std::size_t stop = position + run.size();
        float total = 0.0f;
        while (position < stop) {
            std::size_t piece_end = stop;
            const float scale = text_size_run_scale(size_runs, position);
            for (const TextSizeRun& size_run : size_runs) {
                if (scale != 1.0f && position >= size_run.begin && position < size_run.end) {
                    piece_end = std::min<std::size_t>(piece_end, size_run.end);
                } else if (size_run.begin > position) {
                    piece_end = std::min<std::size_t>(piece_end, size_run.begin);
                }
            }
            const FontFeaturesId features =
                text_feature_run_features(feature_runs, position, style.features);
            for (const TextFeatureRun& feature_run : feature_runs) {
                if (features != style.features && position >= feature_run.begin &&
                    position < feature_run.end) {
                    piece_end = std::min<std::size_t>(piece_end, feature_run.end);
                } else if (feature_run.begin > position) {
                    piece_end = std::min<std::size_t>(piece_end, feature_run.begin);
                }
            }
            total += measure_piece(text.substr(position, piece_end - position), scale, features);
            position = piece_end;
        }
        return total;
    };

    // The first-line box belongs to the first line of the text only: a hard newline starts a
    // paragraph without one. `lead()` is read while the line is still open, so an empty result
    // means "this is the first line".
    const float first_indent =
        (style.first_line_indent > 0.0f ? style.first_line_indent : 0.0f) + style.text_indent;
    const auto lead = [&]() { return result.lines.empty() ? first_indent : 0.0f; };
    auto add_line = [&](float width, std::size_t begin, std::size_t end) {
        const float indent = lead();
        result.lines.push_back(TextLine{
            std::max(0.0f, width + indent), line_height, baseline, begin, end, indent, false, {}});
        result.width = std::max(result.width, std::max(0.0f, width + indent));
    };

    // `white-space-collapse: preserve` (issue #1252) keeps a collapsing mode's runs literal, so
    // an edge blank of an inline piece survives; the preserving modes already behave that way.
    const bool preserve = style.white_space_collapse == WhiteSpaceCollapse::Preserve ||
                          !white_space_collapses(style.white_space);
    if (!constraints.wrap || !white_space_wraps(style.white_space) ||
        !std::isfinite(constraints.max_width)) {
        // The single-line path. Collapsing modes (`normal` with wrapping disabled, `nowrap`) trim
        // the edges and measure every interior run as one space; `pre`, `pre-wrap` and
        // `break-spaces` keep the previous literal single line.
        if (white_space_collapses(style.white_space) && !preserve) {
            const CollapsedLine line = measure_collapsed_line(text, measure_run);
            add_line(line.width, line.begin, line.end);
        } else {
            add_line(measure_run(text), 0, text.size());
        }
        result.height = line_height;
        result.baseline = baseline;
        return finalize_bidi(std::move(result), text);
    }

    const float max_width = std::max(0.1f, constraints.max_width) + kTextFitSlack;
    const bool collapse_gap = white_space_collapses(style.white_space) && !preserve;
    std::size_t begin = 0;
    while (begin <= text.size()) {
        const std::size_t newline = text.find('\n', begin);
        const std::size_t end = newline == std::string_view::npos ? text.size() : newline;
        const std::size_t lines_before = result.lines.size();

        float current = 0.0f;
        bool has_line = false;
        std::size_t line_begin = begin;
        std::size_t line_end = begin;
        // `pre-wrap` preserves the paragraph's edge spaces (CSS Text 3 section 4.1.3). The leading
        // run opens the first line. Spaces that do not fit hang: they never widen the line.
        const bool keeps_edges = style.white_space == WhiteSpace::PreWrap;
        const float hang_limit = std::max(0.1f, constraints.max_width);
        std::size_t text_end = end;
        while (text_end > begin && text[text_end - 1] == '\r') {
            --text_end;
        }
        if (keeps_edges) {
            while (line_end < text_end && is_collapsible_space(text[line_end])) {
                ++line_end;
            }
            if (line_end > begin) {
                current = std::min(measure_run(text.substr(begin, line_end - begin)), hang_limit);
                has_line = true;
            }
        }
        for (const Segment& segment : paragraph_segments(text, begin, end, backend, style)) {
            if (segment.core_begin == segment.core_end) {
                // Whitespace only: trimmed at a line start, and never the content that starts a
                // line. Between two segments its bytes are measured as the gap below.
                continue;
            }
            const float width =
                measure_run(text.substr(segment.core_begin, segment.core_end - segment.core_begin));
            float gap = 0.0f;
            if (has_line) {
                // Interior separators. `normal` collapses a run to one space advance; `pre-wrap`
                // advances the run literally. break-spaces has no gaps: its spaces are units.
                if (collapse_gap) {
                    gap = segment.core_begin > line_end ? measure_run(" ") : 0.0f;
                } else {
                    gap = measure_run(text.substr(line_end, segment.core_begin - line_end));
                }
            }
            if (has_line && current + gap + width + lead() <= max_width) {
                current += gap + width;
                line_end = segment.core_end;
                continue;
            }
            if (has_line) {
                add_line(current, line_begin, line_end);
                has_line = false;
            }
            if (width > max_width && style.overflow_wrap == OverflowWrap::Normal) {
                // `overflow-wrap: normal`: the unit cannot break, so it overflows on a line of its
                // own (a break-all unit is one code point and never gets here).
                add_line(width, segment.core_begin, segment.core_end);
                continue;
            }
            if (width > max_width) {
                std::size_t chunk_begin = segment.core_begin;
                while (chunk_begin < segment.core_end) {
                    const std::string_view remaining =
                        text.substr(chunk_begin, segment.core_end - chunk_begin);
                    // Room on the line this chunk opens: the first line gives up the marker box.
                    const float budget = std::max(0.1f, max_width - lead());
                    std::size_t best = 1;
                    std::size_t low = 1;
                    std::size_t high = codepoint_count(remaining);
                    while (low <= high) {
                        const std::size_t middle = low + (high - low) / 2;
                        const float prefix =
                            measure_run(remaining.substr(0, byte_offset(remaining, middle)));
                        if (prefix <= budget) {
                            best = middle;
                            low = middle + 1;
                        } else if (middle == 1) {
                            break;
                        } else {
                            high = middle - 1;
                        }
                    }
                    const std::size_t fitting = byte_offset(remaining, best);
                    const std::size_t legal = legal_chunk_end(remaining, fitting, backend);
                    const std::size_t chunk_bytes = legal != 0 ? legal : fitting;
                    add_line(measure_run(remaining.substr(0, chunk_bytes)), chunk_begin,
                             chunk_begin + chunk_bytes);
                    chunk_begin += chunk_bytes;
                }
                continue;
            }
            current = width;
            line_begin = segment.core_begin;
            line_end = segment.core_end;
            has_line = true;
        }
        if (has_line) {
            if (keeps_edges && line_end < text_end) {
                const float trailing = measure_run(text.substr(line_end, text_end - line_end));
                current = std::max(current, std::min(current + trailing, hang_limit));
                line_end = text_end;
            }
            add_line(current, line_begin, line_end);
        }
        if (result.lines.size() == lines_before) {
            // A blank (or whitespace-only) paragraph still owns a line box, so a caret after Enter
            // and a trailing newline land on their own line instead of the previous one.
            add_line(0.0f, begin, end);
        }
        if (newline == std::string_view::npos) {
            break;
        }
        begin = newline + 1;
    }

    result.height = static_cast<float>(result.lines.size()) * line_height;
    result.baseline = baseline;
    return finalize_bidi(std::move(result), text);
}

// `text-wrap: balance` (CSS Text 4): Blink balances up to six lines, and so does this. The search
// keeps the greedy line count and finds the narrowest width that still produces it, so the lines
// even out without a new line appearing. It is per text, not per paragraph: a hard newline skips
// it.
constexpr std::size_t kBalanceMaxLines = 6;
constexpr int kBalanceSteps = 10;

template<typename Measure>
TextLayout wrap_balanced(std::string_view text, const TextStyle& style, const FontMetrics& metrics,
                         const TextConstraints& constraints, BreakBackend backend,
                         Measure&& measure) {
    TextLayout layout = wrap_with(text, style, metrics, constraints, backend, measure);
    const bool wraps = constraints.wrap && white_space_wraps(style.white_space) &&
                       std::isfinite(constraints.max_width);
    const std::size_t lines = layout.lines.size();
    if (!style.text_wrap_balance || !wraps || lines < 2 || lines > kBalanceMaxLines ||
        text.find('\n') != std::string_view::npos) {
        return layout;
    }
    float low = 0.0f;
    float high = layout.width;
    TextLayout best;
    bool found = false;
    for (int step = 0; step < kBalanceSteps && high - low > 0.5f; ++step) {
        const float middle = low + (high - low) * 0.5f;
        TextConstraints narrowed = constraints;
        narrowed.max_width = middle;
        TextLayout attempt = wrap_with(text, style, metrics, narrowed, backend, measure);
        if (attempt.lines.size() == lines) {
            high = middle;
            best = std::move(attempt);
            found = true;
        } else {
            low = middle;
        }
    }
    if (!found) {
        return layout;
    }
    // The box keeps the width the greedy wrap gave it; only the lines inside it even out.
    best.width = layout.width;
    return best;
}

// `line-clamp`: keep the first N lines and mark the last one so paint ends it with an ellipsis. The
// height follows the kept lines, which is what makes the clamp a layout fact (a clamped text takes
// N line boxes of room, not all of them).
TextLayout apply_line_clamp(TextLayout layout, const TextStyle& style, float line_height) {
    if (style.max_lines == 0 || layout.lines.size() <= style.max_lines) {
        return layout;
    }
    layout.lines.resize(style.max_lines);
    layout.lines.back().clamped = true;
    layout.width = 0.0f;
    for (const TextLine& line : layout.lines) {
        layout.width = std::max(layout.width, line.width);
    }
    layout.height = static_cast<float>(layout.lines.size()) * line_height;
    return layout;
}

} // namespace

TextLayout layout_text_with_breaks(std::string_view text, const TextStyle& style,
                                   const FontMetrics& metrics, const TextConstraints& constraints,
                                   BreakBackend backend, TextAdvanceMeasure measure,
                                   const void* user) {
    if (text.empty()) {
        return {};
    }
    const float line_height = style.line_height > 0.0f
                                  ? style.line_height
                                  : metrics.ascent + metrics.descent + metrics.line_gap;
    if (measure != nullptr) {
        return apply_line_clamp(
            wrap_balanced(text, style, metrics, constraints, backend,
                          [&](std::string_view run, float scale, FontFeaturesId features) {
                              // The piece lies inside one span run, so it is
                              // shaped at that run's size and features alone;
                              // clearing the run tables keeps the callback's
                              // style from asking for the same split again.
                              TextStyle piece = style;
                              piece.font_size *= scale;
                              piece.size_runs = {};
                              piece.feature_runs = {};
                              piece.features = features;
                              return std::max(0.0f, measure(run, piece, user));
                          }),
            style, line_height);
    }
    const float letter_spacing = style.letter_spacing;
    const float font_size = style.font_size;
    return apply_line_clamp(
        wrap_balanced(text, style, metrics, constraints, backend,
                      [font_size, letter_spacing](std::string_view run, float scale,
                                                  FontFeaturesId /*features*/) {
                          const float advance =
                              std::max(0.1f, font_size * scale * 0.5f + letter_spacing);
                          return static_cast<float>(codepoint_count(run)) * advance;
                      }),
        style, line_height);
}

} // namespace tessera::ui::text

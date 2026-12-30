// SPDX-License-Identifier: MIT
//
// Glyph-run emission for one laid-out text line: the `white-space` paint-time segment transform
// (docs/design/text.md section 6.2), bidi visual-run order, and `text-overflow: ellipsis`
// (section 6.3). Paint consumes byte offsets and the line boxes the layout produced; it never
// shapes or lays out text itself.

#include "paint_text_runs.hpp"
#include "tessera/ui/text/bidi.hpp"
#include "tessera/ui/text/text_layout.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_paint.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::paint::detail {
namespace {

// Advance callback for the text module's measurement seams (bidi offset mapping and the
// `text-overflow: ellipsis` fit): both measure one painted run with this paint's metrics source.
float run_advance(std::string_view text, const text::TextStyle& style, const void* user) {
    return static_cast<const PaintTextMetricsSource*>(user)->advance(text, style);
}

// Emits the painted segment sequence of one source range (docs/design/text.md section 6.2),
// advancing `x`. `single_width` is set when the range is a whole line: if it paints as one run the
// laid-out box width is authoritative, so the painted advance equals the measured line width for
// every metrics source (the sink still shapes `source`).
void emit_range_segments(std::string_view text, const text::TextLine& line, std::size_t begin,
                         std::size_t end, bool trim_edges, std::optional<float> single_width,
                         const text::TextStyle& text_style, const PaintTextMetricsSource& source,
                         float& x, float line_top, const rhi::Color& color, PaintSink& sink,
                         PaintStats& stats, const std::optional<rhi::Color>& selection_color = {},
                         std::size_t selection_begin = 0, std::size_t selection_end = 0) {
    text::PaintedSegmentCursor cursor(text, begin, end, text_style.white_space, trim_edges,
                                      text_style.white_space_collapse);
    text::PaintedSegment first;
    if (!cursor.next(first)) {
        return;
    }
    text::PaintedSegment second;
    const bool has_second = cursor.next(second);
    const bool single = !has_second && first.source_begin == begin && first.source_end == end;

    const auto emit = [&](const text::PaintedSegment& segment, float width) {
        // `::selection { color }` (the decoration path only): a segment whose source range lies in
        // the selection paints in the selection colour. The split is range-inclusive, so a segment
        // that merely touches the range edge still counts; segments were cut at the range (see the
        // sub-range loop below), which makes this test exact. Without a selection colour this picks
        // `color` unchanged, so the plain paths emit byte-identical runs.
        const rhi::Color& painted_color =
            selection_color.has_value() && segment.source_begin < selection_end &&
                    selection_begin < segment.source_end &&
                    segment.source_begin >= selection_begin && segment.source_end <= selection_end
                ? *selection_color
                : color;
        // `text-transform` is applied to the emitted bytes as well as to `PaintTextMetricsSource::
        // advance`, so the painted glyph sequence and the advance the cursor uses are the same
        // bytes. The mapping is 1:1 (ASCII only), so the segment's source offsets and the line's
        // width are untouched, and a line's segment advances still sum to its laid-out width. V1
        // cost: one transformed copy per emitted segment while a transform is active; hoisting that
        // into a caller-owned scratch buffer is a follow-up if a transformed hot scene needs it.
        std::string transformed;
        std::string_view painted = segment.source;
        if (text_style.text_transform != text::TextTransform::None) {
            transformed = text::apply_text_transform(segment.source, text_style.text_transform);
            painted = transformed;
        }
        TextDraw run;
        // The line's start is already snapped. Rounding each segment again would move the glyphs
        // after a split (a selection edge) off the pen the unsplit run uses.
        run.rect = {x, std::round(line_top), width, line.height};
        run.text = painted;
        run.font_size = text_style.font_size;
        run.font_weight = text_style.font_weight;
        run.font_family = text_style.font_family;
        run.features = text_style.features;
        run.color = painted_color;
        run.baseline = std::round(line_top + line.baseline);
        sink.draw_text(run);
        ++stats.texts;
        x += width;
    };
    if (single) {
        emit(first, single_width.value_or(source.advance(first.source, text_style)));
        return;
    }
    emit(first, source.advance(first.source, text_style));
    if (!has_second) {
        return;
    }
    emit(second, source.advance(second.source, text_style));
    while (cursor.next(second)) {
        emit(second, source.advance(second.source, text_style));
    }
}

// Emits one source range split at the selection edges: up to three sub-ranges (before, selected,
// after) through the section 6.2 segment sequence at the advancing `x`, so a selected segment keeps
// its measured advance and visual position. Only the first sub-range trims line edges (the
// whole-range call passes `trim_edges`), matching the unsplit emission's segments exactly;
// sub-ranges are not trimmed again, because a cut after a collapsed run keeps the one space the
// cursor already reserved. `single_width` is the laid-out line width, authoritative only for the
// whole line: a split sub-range measures its own advance, exactly as the unsplit sequence does.
// Without a selection colour (or an empty range) this is the single unsplit call. In an odd-level
// (RTL) visual run the sub-ranges are emitted in reverse logical order, which is their visual
// order: the run's last logical bytes sit at its left edge, so walking the parts backwards from
// `x` places each at its mirrored visual position, the same mapping the selection fill uses.
void emit_range_split(std::string_view text, const text::TextLine& line, std::size_t begin,
                      std::size_t end, bool trim_edges, std::optional<float> single_width,
                      const text::TextStyle& text_style, const PaintTextMetricsSource& source,
                      float& x, float line_top, const rhi::Color& color, PaintSink& sink,
                      PaintStats& stats, const std::optional<rhi::Color>& selection_color,
                      std::size_t selection_begin, std::size_t selection_end, bool rtl_run) {
    if (!selection_color.has_value() || selection_end <= selection_begin) {
        emit_range_segments(text, line, begin, end, trim_edges, single_width, text_style, source, x,
                            line_top, color, sink, stats);
        return;
    }
    const std::size_t cut_begin = std::max(selection_begin, begin);
    const std::size_t cut_end = std::min(selection_end, end);
    if (cut_end <= cut_begin) {
        emit_range_segments(text, line, begin, end, trim_edges, single_width, text_style, source, x,
                            line_top, color, sink, stats);
        return;
    }
    const auto emit_part = [&](std::size_t part_begin, std::size_t part_end, bool trim) {
        if (part_end <= part_begin) {
            return;
        }
        const bool selected = part_begin >= cut_begin && part_end <= cut_end;
        if (selected) {
            emit_range_segments(text, line, part_begin, part_end, false, std::nullopt, text_style,
                                source, x, line_top, color, sink, stats, selection_color,
                                selection_begin, selection_end);
        } else {
            emit_range_segments(text, line, part_begin, part_end, trim, std::nullopt, text_style,
                                source, x, line_top, color, sink, stats);
        }
    };
    if (!rtl_run) {
        emit_part(begin, cut_begin, trim_edges);
        emit_part(cut_begin, cut_end, false);
        emit_part(cut_end, end, false);
    } else {
        emit_part(cut_end, end, false);
        emit_part(cut_begin, cut_end, false);
        emit_part(begin, cut_begin, trim_edges);
    }
}

// Paints one `text-overflow: ellipsis` line: the fitted logical prefix, emitted through the same
// section 6.2 segment sequence, followed by exactly one U+2026 when the fit reserved room for it.
// Bidi lines keep their visual-run order: each surviving run is clipped to the logical cut, so a
// run that begins after it paints nothing. Nothing here allocates or lays out again.
void emit_ellipsized_line(const text::TextLine& line, std::string_view text,
                          const text::PaintedEllipsis& fit, const text::TextStyle& text_style,
                          const PaintTextMetricsSource& source, float line_x, float line_top,
                          const rhi::Color& color, PaintSink& sink, PaintStats& stats) {
    const std::size_t cut = std::min(std::max(fit.source_end, line.begin), line.end);
    float x = std::round(line_x);
    // The cut is not a line edge: the layout already trimmed the line's real edges, and the fit
    // counted the segment sequence up to `cut`, so the truncated range must not trim again (a cut
    // that lands after a collapsed run keeps the one space the fit reserved).
    if (line.visual_runs.empty()) {
        emit_range_segments(text, line, line.begin, cut, false, std::nullopt, text_style, source, x,
                            line_top, color, sink, stats);
    } else {
        for (const text::BidiVisualRun& visual_run : line.visual_runs) {
            if (visual_run.end <= visual_run.begin || visual_run.begin >= cut) {
                continue;
            }
            emit_range_segments(text, line, visual_run.begin, std::min(visual_run.end, cut), false,
                                std::nullopt, text_style, source, x, line_top, color, sink, stats);
        }
    }
    if (!fit.ellipsis) {
        return;
    }
    TextDraw ellipsis;
    const float width = source.advance(text::kEllipsisUtf8, text_style);
    ellipsis.rect = {x, std::round(line_top), width, line.height};
    ellipsis.text = text::kEllipsisUtf8;
    ellipsis.font_size = text_style.font_size;
    ellipsis.font_weight = text_style.font_weight;
    ellipsis.font_family = text_style.font_family;
    ellipsis.features = text_style.features;
    ellipsis.color = color;
    ellipsis.baseline = std::round(line_top + line.baseline);
    sink.draw_text(ellipsis);
    ++stats.texts;
}

} // namespace

float line_offset_x(std::string_view text, const text::TextLine& line, std::size_t offset,
                    const text::TextStyle& style, const PaintTextMetricsSource& source) {
    if (line.visual_runs.empty()) {
        const std::size_t clamped = std::min(std::max(offset, line.begin), line.end);
        float x = 0.0f;
        text::PaintedSegmentCursor cursor(text, line.begin, clamped, style.white_space, false,
                                          style.white_space_collapse);
        text::PaintedSegment segment;
        while (cursor.next(segment)) {
            x += source.advance(segment.source, style);
        }
        return x;
    }
    return text::bidi_offset_x(text, line, offset, style, &run_advance, &source);
}

} // namespace tessera::ui::paint::detail

namespace tessera::ui::paint::detail {

void emit_line_runs(const text::TextLine& line, std::string_view text,
                    const text::TextStyle& text_style, const PaintTextMetricsSource& source,
                    float line_x, float line_top, float available_width, const rhi::Color& color,
                    PaintSink& sink, PaintStats& stats) {
    emit_line_runs(line, text, text_style, source, line_x, line_top, available_width, color,
                   std::nullopt, 0, 0, sink, stats);
}

void emit_line_runs(const text::TextLine& line, std::string_view text,
                    const text::TextStyle& text_style, const PaintTextMetricsSource& source,
                    float line_x, float line_top, float available_width,
                    const rhi::Color& base_color, const std::optional<rhi::Color>& color,
                    std::size_t begin, std::size_t end, PaintSink& sink, PaintStats& stats) {
    if (line.end <= line.begin) {
        return;
    }
    // The first-line box (a list marker, TextStyle::first_line_indent) is part of `line.width` but
    // holds no glyphs: they start after it and have the rest of the room.
    const float glyph_x = line_x + line.indent;
    // A `line-clamp`ed last line ends in an ellipsis whether or not it overflows its box.
    if (line.clamped || (text_style.text_overflow == text::TextOverflow::Ellipsis &&
                         line.width > available_width)) {
        // Paint-side only: the fit reuses the metrics seam and the section 6.2 views, so layout,
        // line boxes, baselines and the measure cache stay exactly what `clip` produces.
        const text::PaintedEllipsis fit = text::fit_ellipsis_prefix(
            text, line.begin, line.end, text_style.white_space,
            std::max(0.0f, available_width - line.indent), text_style, &run_advance, &source);
        // The ellipsis path clamps to the fitted prefix and never splits: a decoration field
        // paints with clip overflow (see `paint_text_decoration`), so `color` is nullopt there.
        emit_ellipsized_line(line, text, fit, text_style, source, glyph_x, line_top, base_color,
                             sink, stats);
        return;
    }
    if (line.visual_runs.empty()) {
        float x = std::round(glyph_x);
        emit_range_split(text, line, line.begin, line.end, true, line.width - line.indent,
                         text_style, source, x, line_top, base_color, sink, stats, color, begin,
                         end, false);
        return;
    }
    float x = std::round(glyph_x);
    for (const text::BidiVisualRun& visual_run : line.visual_runs) {
        if (visual_run.end <= visual_run.begin) {
            continue;
        }
        emit_range_split(text, line, visual_run.begin, visual_run.end, false, std::nullopt,
                         text_style, source, x, line_top, base_color, sink, stats, color, begin,
                         end, (visual_run.level & 1U) != 0U);
    }
}

} // namespace tessera::ui::paint::detail

namespace tessera::ui::paint {

CaretBox caret_box(std::string_view text, const text::TextLayout& layout, std::size_t byte_offset,
                   const text::TextStyle& style, const PaintTextMetricsSource& source,
                   float device_scale, float line_x, float line_top) {
    CaretBox box;
    if (layout.lines.empty()) {
        return box;
    }
    const std::size_t caret = std::min(byte_offset, text.size());
    // The line the caret belongs to: the first whose range contains it, else the last. The same
    // rule the paint loop uses, so the box and the drawn caret never disagree. `caret` is an
    // insertion point (`line.end` included), and a caret at the text's end is one past the last
    // byte, which only the last line's `end` can match.
    const text::TextLine* caret_line = &layout.lines.back();
    for (const text::TextLine& line : layout.lines) {
        if (caret >= line.begin && caret <= line.end) {
            caret_line = &line;
            break;
        }
    }
    // A line's `end` excludes the trailing collapsible run the wrap trimmed (issue #1275), so a
    // caret after a typed trailing space would clamp back to just before it and appear not to move
    // until the next character. The space is still part of what the user typed, so the offset is
    // extended over the line's trimmed tail within the untrimmed text: the next line's `begin` (or
    // the text end) bounds it.
    const std::size_t line_index = static_cast<std::size_t>(caret_line - layout.lines.data());
    const std::size_t untrimmed_end =
        line_index + 1 < layout.lines.size() ? layout.lines[line_index + 1].begin : text.size();
    std::size_t usable_end = caret_line->end;
    if (caret > caret_line->end && text::white_space_trims_edges(style.white_space) &&
        style.white_space_collapse != text::WhiteSpaceCollapse::Preserve) {
        usable_end = std::max(caret_line->end, std::min(caret, untrimmed_end));
    }
    const std::size_t clamped = std::min(caret, usable_end);
    box.x = line_x + detail::line_offset_x(text, *caret_line, clamped, style, source);
    // The tail is past `line.end`, which `line_offset_x` clamps to, so its advance is added here.
    // The trim only ever removes collapsible runs, so the tail is a run of them and each collapses
    // to one space, the advance the wrap measured between two units.
    if (clamped > caret_line->end) {
        box.x += source.advance(" ", style);
    }
    // `line_top` is the caret's OWN line origin, in the caller's coordinates. Paint passes the
    // `LineGeometry::top` it already computed, which is absolute; a caller with no alignment passes
    // the accumulated height. Not adding the preceding lines here is what keeps the two identical.
    box.y = line_top;
    // The painted caret is 1 px at device scale 1 and 2 px at >= 2; the IME wants the same width so
    // its suggestion strip lines up with what the user sees.
    box.width = device_scale >= 2.0f ? 2.0f : 1.0f;
    box.height = caret_line->height;
    return box;
}
} // namespace tessera::ui::paint

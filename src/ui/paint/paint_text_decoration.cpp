// SPDX-License-Identifier: MIT
//
// PaintData text decoration emission: selection fills behind the glyph runs, the IME
// preedit run/underline, and the caret on top, plus the single-line horizontal window
// that keeps the caret inside the field. Split out of `paint_text.cpp` so each file
// stays within the source-size limit; paint still consumes byte offsets only and never
// reads the edit buffer.

#include "paint_text_decoration.hpp"
#include "paint_text_flex.hpp"
#include "paint_text_runs.hpp"
#include "tessera/ui/paint/text_field_geometry.hpp"
#include "tessera/ui/text/text_paint.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::paint::detail {

// Chrome paints a placeholder `#757575` on a white field. The same black text at this alpha is that
// colour, and unlike a fixed grey it still reads on a dark theme (`::placeholder` does not match
// yet).
static constexpr float kPlaceholderAlpha = 138.0f / 255.0f;

void paint_text_decoration(const PaintData& data, const rhi::Rect& content,
                           const text::TextStyle& text_style, const rhi::Color& text_color,
                           const rhi::Color& selection_color,
                           const std::optional<rhi::Color>& selection_text_color,
                           const rhi::Color& caret_color, bool wrap, PaintTextAlign align,
                           const std::optional<PaintTextAlign>& last_align, PaintSink& sink,
                           PaintStats& stats, const PaintContext& context) {
    const TextDecoration& decoration = *data.decoration();
    // An empty field shows its placeholder in place of the (empty) value, faded.
    const bool placeholder_shown =
        data.text.empty() && !decoration.composition_active && !decoration.placeholder.empty();
    const std::string& source = placeholder_shown ? decoration.placeholder : data.text;
    // An uncommitted preedit is laid out inline (issue #1894): the composed line is the committed
    // text with the replaced range swapped for the preedit bytes, so the suffix shifts right, the
    // preedit width counts toward the caret scroll window, and the preedit is underlined in the
    // field's own font. Offsets from the decoration address the committed text and are mapped
    // through `map_offset`; a caret at the insertion point lands after the preedit.
    const bool inline_preedit = decoration.composition_active && !decoration.preedit_text.empty();
    const std::size_t replace_begin =
        std::min({decoration.preedit_begin, decoration.preedit_end, source.size()});
    const std::size_t replace_end =
        std::min(std::max(decoration.preedit_begin, decoration.preedit_end), source.size());
    std::string composed;
    if (inline_preedit) {
        composed.reserve(source.size() + decoration.preedit_text.size());
        composed.append(source, 0, replace_begin);
        composed.append(decoration.preedit_text);
        composed.append(source, replace_end, std::string::npos);
    }
    const std::string& text = inline_preedit ? composed : source;
    const auto map_offset = [&](std::size_t offset) {
        if (!inline_preedit || offset < replace_begin) {
            return offset;
        }
        if (offset >= replace_end) {
            return offset - (replace_end - replace_begin) + decoration.preedit_text.size();
        }
        return replace_begin;
    };
    const rhi::Color color =
        placeholder_shown
            ? rhi::Color{text_color.r, text_color.g, text_color.b, text_color.a * kPlaceholderAlpha}
            : text_color;
    StubPaintTextMetrics stub_source;
    const PaintTextMetricsSource* metrics_source =
        context.text_metrics_source != nullptr ? context.text_metrics_source : &stub_source;

    text::TextConstraints constraints;
    constraints.wrap = wrap;
    constraints.max_width = content.width;
    // Keyed through the pipeline cache (max_lines = data->max_lines, truncated by build()); the
    // empty-layout synthesized caret line below mutates a local copy, never the cached entry.
    text::TextLayout fallback_layout;
    const text::TextLayout* layout_ptr = nullptr;
    if (context.text_layout_cache != nullptr && context.text_layout_cache->enabled()) {
        layout_ptr = &context.text_layout_cache->get(text, text_style, constraints, *metrics_source,
                                                     data.max_lines);
    } else {
        fallback_layout = metrics_source->layout(text, text_style, constraints);
        if (data.max_lines > 0 && fallback_layout.lines.size() > data.max_lines) {
            fallback_layout.lines.resize(data.max_lines);
        }
        layout_ptr = &fallback_layout;
    }
    text::TextLayout local_layout = *layout_ptr;
    if (local_layout.lines.empty()) {
        // An active IME preedit must render even when the committed text is empty (there is no
        // glyph run to borrow a line box from): synthesize the same line box the text layout would
        // produce, using the metrics source (paint still does not shape or lay out the preedit).
        if (!data.decoration() || !(data.decoration()->composition_active || placeholder_shown)) {
            return;
        }
        const text::FontMetrics fallback = metrics_source->metrics(text_style);
        text::TextLine line;
        line.height = fallback.ascent + fallback.descent + fallback.line_gap;
        line.baseline = fallback.ascent;
        local_layout.lines.push_back(line);
    }

    // The horizontal window of a non-wrapping field (docs/specs/text-editing-v1.md section 7,
    // `scrollPolicy: "caret"`): the line paints shifted left by the scroll that keeps the caret
    // inside the content box. The metrics source measures the caret prefix the same way the caret
    // box below does, so the painted caret lands exactly where the geometry helpers put the IME
    // rect. A wrapping field never scrolls sideways, and a line that fits scrolls by zero. The
    // window is resolved even for a stored zero: a caret already past the edge (a value installed
    // without the runtime scrolling, or a box that just shrank) still pulls the text into view.
    const bool scrolls = !wrap && !local_layout.lines.empty();
    const text::TextLine& caret_line = local_layout.lines.front();
    const float caret_prefix =
        scrolls ? line_offset_x(text, caret_line,
                                std::min(map_offset(decoration.caret_byte_offset), text.size()),
                                text_style, *metrics_source)
                : 0.0f;
    const float scroll_x =
        scrolls ? field_scroll_x(decoration.scroll_x, caret_prefix, caret_line.width, content.width)
                : 0.0f;

    struct LineGeometry {
        text::TextLine line;
        float x = 0.0f;
        float top = 0.0f;
    };
    std::vector<LineGeometry> lines;
    lines.reserve(local_layout.lines.size());
    float line_top = content.y;
    for (std::size_t index = 0; index < local_layout.lines.size(); ++index) {
        const text::TextLine& line = local_layout.lines[index];
        const PaintTextAlign this_align =
            line_align(align, last_align, index, local_layout.lines.size());
        const float line_x =
            aligned_line_x(this_align, content.x, content.width, line.width) - scroll_x;
        lines.push_back(LineGeometry{line, line_x, line_top});
        line_top += line.height;
    }

    std::size_t selection_begin = std::min(map_offset(decoration.selection_begin), text.size());
    std::size_t selection_end = std::min(map_offset(decoration.selection_end), text.size());
    if (selection_begin > selection_end) {
        std::swap(selection_begin, selection_end);
    }
    if (selection_end > selection_begin && selection_color.a > 0.0f) {
        for (const LineGeometry& geometry : lines) {
            const text::TextLine& line = geometry.line;
            if (line.visual_runs.empty()) {
                const std::size_t start = std::max(selection_begin, line.begin);
                const std::size_t end = std::min(selection_end, line.end);
                if (end <= start) {
                    continue;
                }
                const float start_x = line_offset_x(text, line, start, text_style, *metrics_source);
                const float end_x = line_offset_x(text, line, end, text_style, *metrics_source);
                sink.fill_rect({std::round(geometry.x + std::min(start_x, end_x)),
                                std::round(geometry.top), std::round(std::abs(end_x - start_x)),
                                line.height},
                               selection_color);
                continue;
            }
            // One rectangle per visual run: a selection spanning a direction change is the union of
            // run-local visual intervals; selection uses run-local affinity (an RTL run's logical
            // start is its visual right edge), unlike the caret's global join affinity.
            float run_x = geometry.x;
            for (const text::BidiVisualRun& visual_run : line.visual_runs) {
                const std::string_view run_text = std::string_view(text).substr(
                    visual_run.begin, visual_run.end - visual_run.begin);
                const float run_width = metrics_source->advance(run_text, text_style);
                const std::size_t start = std::max(selection_begin, visual_run.begin);
                const std::size_t end = std::min(selection_end, visual_run.end);
                if (end > start) {
                    const float start_prefix = metrics_source->advance(
                        std::string_view(text).substr(visual_run.begin, start - visual_run.begin),
                        text_style);
                    const float end_prefix = metrics_source->advance(
                        std::string_view(text).substr(visual_run.begin, end - visual_run.begin),
                        text_style);
                    float x0 = run_x + start_prefix;
                    float x1 = run_x + end_prefix;
                    if ((visual_run.level & 1U) != 0U) {
                        x0 = run_x + run_width - start_prefix;
                        x1 = run_x + run_width - end_prefix;
                    }
                    sink.fill_rect({std::round(std::min(x0, x1)), std::round(geometry.top),
                                    std::round(std::abs(x1 - x0)), line.height},
                                   selection_color);
                }
                run_x += run_width;
            }
        }
    }

    // Glyph runs: selection above, text now (per line so the geometry matches the decoration).
    // Caret/selection/preedit paint the laid-out line verbatim: truncating under an editing caret
    // would desynchronize the byte offsets from what is drawn, so `text-overflow` is clip here.
    for (const LineGeometry& geometry : lines) {
        emit_line_runs(geometry.line, text, text_style, *metrics_source, geometry.x, geometry.top,
                       std::numeric_limits<float>::infinity(), color, selection_text_color,
                       selection_begin, selection_end, sink, stats);
    }

    // IME preedit: underline the composition range. With an inline preedit the range is the
    // preedit's own bytes inside the composed line; otherwise it is the replaced committed range.
    if (decoration.composition_active) {
        const std::size_t range_begin = replace_begin;
        const std::size_t range_end =
            inline_preedit ? replace_begin + decoration.preedit_text.size() : replace_end;
        const float thickness = context.device_scale >= 2.0f ? 2.0f : 1.0f;

        if (decoration.preedit_underline) {
            // The composition is in the painted text: underline just its range.
            for (const LineGeometry& geometry : lines) {
                const text::TextLine& line = geometry.line;
                const std::size_t start = std::max(range_begin, line.begin);
                const std::size_t stop = std::min(range_end, line.end);
                if (stop <= start) {
                    continue;
                }
                const float start_width =
                    line_offset_x(text, line, start, text_style, *metrics_source);
                const float stop_width =
                    line_offset_x(text, line, stop, text_style, *metrics_source);
                const float left = std::min(start_width, stop_width);
                const float right = std::max(start_width, stop_width);
                sink.fill_rect({std::round(geometry.x + left),
                                std::round(geometry.top + line.height - thickness),
                                std::round(right - left), thickness},
                               color);
            }
        }
    }

    // One caret box resolver for the caret and the two touch handles: all three paint the
    // geometry `caret_box` produces from the same line boxes, so a handle can never drift from
    // the endpoint it grabs. A line break matches two ranges; the FIRST is where the caret was
    // typed, and the same rule picks the handle's line.
    text::TextLayout caret_layout;
    caret_layout.lines.reserve(lines.size());
    for (const LineGeometry& geometry : lines) {
        caret_layout.lines.push_back(geometry.line);
    }
    const auto caret_box_at = [&](std::size_t offset) -> CaretBox {
        const std::size_t caret = std::min(offset, text.size());
        const LineGeometry* on = &lines.back();
        for (const LineGeometry& geometry : lines) {
            if (caret >= geometry.line.begin && caret <= geometry.line.end) {
                on = &geometry;
                break;
            }
        }
        return caret_box(text, caret_layout, caret, text_style, *metrics_source,
                         context.device_scale, on->x, on->top);
    };

    const bool caret_visible = decoration.caret_visible && decoration.blink_phase >= 0.5f;
    if (caret_visible && caret_color.a > 0.0f) {
        // The shared helper, so the IME's `requestCursorUpdates` answer is this geometry exactly.
        const CaretBox box = caret_box_at(map_offset(decoration.caret_byte_offset));
        sink.fill_rect(
            {std::round(box.x), std::round(box.y), std::max(box.width, 1.0f), box.height},
            caret_color);
    }

    // Static-text touch handles (issue #1326 tail): paint-only grab dots at the selection's two
    // endpoints. A handle flag is only set while the settled range is readable, so a clear also
    // clears the dots; paint needs no selection-controller access beyond the byte offsets already
    // in the decoration.
    if ((decoration.show_start_handle || decoration.show_end_handle) && caret_color.a > 0.0f) {
        const auto draw_handle = [&](std::size_t offset) {
            const CaretBox handle = selection_handle_box(caret_box_at(offset));
            sink.fill_rounded_rect(
                {std::round(handle.x), std::round(handle.y), handle.width, handle.height},
                caret_color, kSelectionHandleRadius);
        };
        if (decoration.show_start_handle) {
            draw_handle(map_offset(decoration.selection_begin));
        }
        if (decoration.show_end_handle) {
            draw_handle(map_offset(decoration.selection_end));
        }
    }
}

} // namespace tessera::ui::paint::detail

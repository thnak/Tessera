// SPDX-License-Identifier: MIT
//
// PaintData text payload emission: single-run, wrapped and bidi glyph runs, plus the caret,
// selection and IME preedit decoration. Paint consumes byte offsets and resolves them through the
// same line boxes the layout produced; it never shapes or lays out text itself.

#include "lcd_text_sink.hpp"
#include "paint_list_marker.hpp"
#include "paint_properties.hpp"
#include "paint_selection.hpp"
#include "paint_text.hpp"
#include "paint_text_decoration.hpp"
#include "paint_text_flex.hpp"
#include "paint_text_rules.hpp"
#include "paint_text_runs.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/text/font_metrics.hpp"
#include "tessera/ui/text/text_layout.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_paint.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::paint::detail {
namespace {

// The advance seam the inside marker measures its counter with: paint's own metrics source.
float marker_advance(std::string_view text, const text::TextStyle& style, const void* user) {
    return static_cast<const PaintTextMetricsSource*>(user)->advance(text, style);
}

} // namespace

void paint_text_lines(const Node& node, const style::ComputedStyle& style, const rhi::Rect& rect,
                      float opacity, PaintSink& sink, PaintStats& stats,
                      const PaintContext& context, bool lcd) {
    if (lcd) {
        // Tag every run this node emits once, instead of at each of the seven TextDraw sites.
        LcdTextSink tagged(sink);
        paint_text_lines(node, style, rect, opacity, tagged, stats, context, false);
        return;
    }
    const auto& data = node.paint_data();
    if (!data || data->kind != PaintKind::Text) {
        return;
    }
    // Empty text normally paints nothing, but an active IME preedit still renders at the caret.
    if (data->text.empty() && !(data->decoration() && (data->decoration()->composition_active ||
                                                       !data->decoration()->placeholder.empty()))) {
        return;
    }
    if (rect.width <= 0.0f || rect.height <= 0.0f) {
        return;
    }
    if (opacity <= 0.0f) {
        return;
    }

    // A named `font-variant-alternates` argument resolves against the sheet's
    // `@font-feature-values` table when the provider carries one (issue #1031 part 2).
    const style::FontFeatureValuesTable* feature_values =
        context.styles != nullptr ? context.styles->font_feature_values() : nullptr;
    text::TextStyle text_style = text::text_style_from(style, feature_values);
    if (data->text_style().font_size > 0.0f) {
        text_style.font_size = data->text_style().font_size;
    }
    if (data->text_style().font_weight > 0) {
        text_style.font_weight = data->text_style().font_weight;
    }

    const ParsedPaintStyle& parsed_style = detail::parsed_paint_style(style);
    const float padding_left = parsed_style.padding_left;
    const float padding_right = parsed_style.padding_right;
    const float padding_top = parsed_style.padding_top;
    const float padding_bottom = parsed_style.padding_bottom;
    const float content_width = std::max(0.0f, rect.width - padding_left - padding_right);
    float content_height = std::max(0.0f, rect.height - padding_top - padding_bottom);
    const float content_x = rect.x + padding_left;
    float content_y = rect.y + padding_top;

    rhi::Color color = data->text_style().color.value_or(detail::current_color(style));
    color.a *= opacity;
    if (content_width <= 0.0f || content_height <= 0.0f || color.a <= 0.0f ||
        text_style.font_size <= 0.0f) {
        return;
    }

    StubPaintTextMetrics stub_source;
    const PaintTextMetricsSource* metrics_source =
        context.text_metrics_source != nullptr ? context.text_metrics_source : &stub_source;
    // `list-style-position: inside`: the first Text of the item reserves the marker's box at the
    // start of its first line (docs/design/list-style-inside.md) before anything is measured.
    std::optional<InsideMarker> inside_marker_box;
    if (context.styles != nullptr && !data->decoration()) {
        inside_marker_box = inside_marker(node, *context.styles, &marker_advance, metrics_source);
        if (inside_marker_box) {
            text_style.first_line_indent = inside_marker_box->width;
            if (!inside_marker_box->image.empty() && context.marker_image_available != nullptr &&
                !context.marker_image_available(context.marker_image_user,
                                                inside_marker_box->image)) {
                inside_marker_box->image.clear();
            }
        }
    }
    // A Text wraps, as in a browser, unless `white-space` forbids it or layout gave it one line.
    const bool wrap =
        text_wraps(node.element_kind(), *data, text_style.white_space, *metrics_source, text_style,
                   content_width, content_height, context.text_layout_cache);
    const FlexTextCentering flex = flex_text_centering(node.element_kind(), style);
    PaintTextAlign text_align = data->text_align.value_or(computed_text_align(style));
    text_align = flex.horizontal ? PaintTextAlign::Center : text_align;
    // `text-align-last` acts on the last line only, so it is separate from `text_align` above; a
    // flex-centred leaf ignores both, as its own centring wins.
    const std::optional<PaintTextAlign> last_align =
        flex.horizontal ? std::nullopt : computed_text_align_last(style);
    if (((node.element_kind() == ElementKind::TextInput ||
          node.element_kind() == ElementKind::Button) &&
         !wrap) ||
        flex.vertical) {
        // A single-line field and a button's caption centre their line in the content box, as a
        // browser does (the caption is the node's own text, so no flex item exists for
        // `align-items` to centre, issue #602); so does a flex `Text` leaf (`flex`). A `TextArea`
        // and ordinary `Text` stay top-aligned. Caret and selection use the same content box.
        text::TextConstraints one_line;
        one_line.wrap = wrap;
        one_line.max_width = content_width;
        // Keyed through the pipeline cache (max_lines 0: the probe needs the true line heights).
        text::TextLayout local_probe;
        const text::TextLayout* probe = nullptr;
        if (context.text_layout_cache != nullptr && context.text_layout_cache->enabled()) {
            probe = &context.text_layout_cache->get(
                data->text.empty() ? std::string_view("x") : std::string_view(data->text),
                text_style, one_line, *metrics_source, 0);
        } else {
            probe = &metrics_source->borrow_layout(
                data->text.empty() ? std::string_view("x") : std::string_view(data->text),
                text_style, one_line, local_probe);
        }
        if (!probe->lines.empty()) {
            float lines_height = 0.0f;
            for (const text::TextLine& line : probe->lines) {
                lines_height += line.height;
            }
            const float offset = std::max(0.0f, (content_height - lines_height) * 0.5f);
            content_y += offset;
            content_height = std::max(0.0f, content_height - offset);
        }
    }
    // `vertical-align` is a paint-time baseline shift (docs/design/text-decoration.md): the line
    // box, the node's size and every layout cache stay as `baseline` produces them, and the text
    // and its rules move together.
    content_y -= text_style.baseline_shift;
    if (inside_marker_box) {
        paint_inside_marker(*inside_marker_box, data->text, text_style, *metrics_source, wrap,
                            {content_x, content_y, content_width, content_height}, text_align,
                            opacity, sink, stats, context.text_layout_cache);
    }
    const TextRuleStyle rules = resolve_text_rules(style, text_style, color, opacity);
    const auto paint_rules = [&](const text::TextLine& line, float left, float available,
                                 float line_top) {
        if (rules.lines != 0) {
            // The first-line box is not text: no underline runs through a list marker's room.
            emit_text_rules(rules, metrics_source->metrics(text_style), text_style.font_size,
                            left + line.indent, left + std::min(line.width, available),
                            line_top + line.baseline, sink);
        }
    };
    if (!data->spans().empty() && !data->decoration()) {
        // Inline spans: one measured paragraph, per-span painted runs (issue #229).
        paint_spanned_text(node, text_style, {content_x, content_y, content_width, content_height},
                           color, rules, opacity, wrap, text_align, data->max_lines, context, sink,
                           stats);
        return;
    }
    if (data->decoration()) {
        paint_text_decoration(
            *data, {content_x, content_y, content_width, content_height}, text_style, color,
            selection_fill(data->decoration()->has_selection(), node, style, context, color,
                           opacity),
            selection_text_color(node, style, context, color, opacity),
            caret_fill(style, color, opacity), wrap, text_align, last_align, sink, stats, context);
        return;
    }
    if (!wrap) {
        // One line. The fast path below (whole text painted as one run) stays the pre-transform
        // single draw, so ordinary text keeps the box rect and sink top-alignment byte-identical.
        // A collapsing mode that trims edges or collapses an interior run, or bidi text that needs
        // the line's visual runs, emits the painted segment sequence instead.
        text::TextConstraints no_wrap_constraints;
        no_wrap_constraints.wrap = false;
        no_wrap_constraints.max_width = content_width;
        // Keyed through the pipeline cache (max_lines = data->max_lines: build() truncates, and
        // the key's max_lines field keeps a clamped entry from answering an untruncated probe).
        text::TextLayout local_no_wrap;
        const text::TextLayout* no_wrap_ptr = nullptr;
        if (context.text_layout_cache != nullptr && context.text_layout_cache->enabled()) {
            no_wrap_ptr = &context.text_layout_cache->get(
                data->text, text_style, no_wrap_constraints, *metrics_source, data->max_lines);
        } else {
            // Only the first line is read, so a `max_lines` clamp changes nothing here.
            no_wrap_ptr = &metrics_source->borrow_layout(data->text, text_style,
                                                         no_wrap_constraints, local_no_wrap);
        }
        const text::TextLayout& no_wrap_layout = *no_wrap_ptr;
        if (no_wrap_layout.lines.empty()) {
            return;
        }
        const text::TextLine& line = no_wrap_layout.lines.front();
        // A baseline override (SVG `<text>`, #1159) places the first line's baseline at a fixed
        // offset from the node's top edge; `line.baseline` is the metrics-derived line-box
        // distance.
        const std::optional<float> baseline_override = data->text_style().baseline_offset;
        const float line_top =
            baseline_override.has_value() ? rect.y + *baseline_override - line.baseline : content_y;
        // Alignment first: the ellipsis fit is what the line has left from its start offset, so an
        // over-wide line (the documented case) starts at the content box and gets its full width.
        float line_x = content_x;
        const PaintTextAlign line_align = text_align;
        if (line_align == PaintTextAlign::Center) {
            line_x += (content_width - line.width) * 0.5f;
        } else if (line_align == PaintTextAlign::End) {
            line_x += content_width - line.width;
        }
        line_x = std::max(content_x, line_x);
        const float available_width = std::max(0.0f, content_x + content_width - line_x);
        const bool truncate = text_style.text_overflow == text::TextOverflow::Ellipsis &&
                              line.width > available_width;
        bool identity = false;
        if (!truncate && line.visual_runs.empty()) {
            text::PaintedSegmentCursor cursor(data->text, line.begin, line.end,
                                              text_style.white_space, true,
                                              text_style.white_space_collapse);
            text::PaintedSegment only;
            text::PaintedSegment extra;
            identity = cursor.next(only) && !cursor.next(extra) && only.source_begin == 0 &&
                       only.source_end == data->text.size();
        }
        if (!identity) {
            emit_line_runs(line, data->text, text_style, *metrics_source, line_x, line_top,
                           available_width, color, sink, stats);
            paint_rules(line, line_x, available_width, line_top);
            return;
        }
        TextDraw run;
        // The run starts at the aligned origin, not the content-box origin: the sink draws from
        // `rect.x` as the pen start, so `content_x` here would discard the alignment computed above
        // for every single-line run (issue #313). The width narrows to what is left from there,
        // matching `available_width` of the run-sequence path.
        run.rect = {line_x + line.indent, line_top, std::max(0.0f, available_width - line.indent),
                    content_height};
        // The sink puts the baseline at `rect.y + ascent` unless told otherwise; an explicit
        // `line-height` moves it by the half-leading, so say where the line layout put it, and an
        // explicit baseline offset overrides both.
        const float half_leading = line.baseline - metrics_source->metrics(text_style).ascent;
        if (baseline_override.has_value()) {
            run.baseline = rect.y + *baseline_override;
        } else if (std::abs(half_leading) > 0.01f) {
            run.baseline = content_y + line.baseline;
        }
        // The whole line paints as one run: emit the transformed bytes, exactly what the measured
        // wrap used, so the painted sequence matches the (transformed) line width.
        std::string transformed;
        std::string_view painted = data->text;
        if (text_style.text_transform != text::TextTransform::None) {
            transformed = text::apply_text_transform(data->text, text_style.text_transform);
            painted = transformed;
        }
        run.text = painted;
        run.font_size = text_style.font_size;
        run.font_weight = text_style.font_weight;
        run.features = text_style.features;
        run.color = color;
        sink.draw_text(run);
        ++stats.texts;
        paint_rules(line, line_x, available_width, line_top);
        return;
    }

    text::TextConstraints constraints;
    constraints.wrap = true;
    constraints.max_width = content_width;

    // Caller-owned cache: a hit returns stable line boxes without recomputing or allocating; a
    // miss computes exactly what the uncached path would and stores the (already max_lines
    // truncated) result. Null cache keeps the uncached behavior.
    text::TextLayout local_layout;
    const text::TextLayout* layout = nullptr;
    if (context.text_layout_cache != nullptr && context.text_layout_cache->enabled()) {
        layout = &context.text_layout_cache->get(data->text, text_style, constraints,
                                                 *metrics_source, data->max_lines);
    } else {
        layout = &metrics_source->borrow_layout(data->text, text_style, constraints, local_layout);
    }

    float line_top = content_y;
    // A borrowed layout holds every line: the `max_lines` clamp is applied while reading it.
    const std::size_t line_count =
        data->max_lines > 0 ? std::min<std::size_t>(layout->lines.size(), data->max_lines)
                            : layout->lines.size();
    for (std::size_t index = 0; index < line_count; ++index) {
        const text::TextLine& line = layout->lines[index];
        const PaintTextAlign align = line_align(text_align, last_align, index, line_count);
        const float line_x = aligned_line_x(align, content_x, content_width, line.width);
        emit_line_runs(line, data->text, text_style, *metrics_source, line_x, line_top,
                       std::max(0.0f, content_x + content_width - line_x), color, sink, stats);
        paint_rules(line, line_x, std::max(0.0f, content_x + content_width - line_x), line_top);
        line_top += line.height;
    }
}

} // namespace tessera::ui::paint::detail

// SPDX-License-Identifier: MIT

#include "flow_figure_internal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tessera::ui::figure {
namespace {

using rendering::path::PointF;

PointF centre(const rhi::Rect& rect) noexcept {
    return {rect.x + rect.width * 0.5F, rect.y + rect.height * 0.5F};
}

rhi::Rect clamp_rect(rhi::Rect rect, const rhi::Extent2D& size) noexcept {
    if (size.width == 0U || size.height == 0U) {
        return rect;
    }
    const float max_x = static_cast<float>(size.width);
    const float max_y = static_cast<float>(size.height);
    rect.x = std::clamp(rect.x, 0.0F, max_x);
    rect.y = std::clamp(rect.y, 0.0F, max_y);
    rect.width = std::min(std::max(rect.width, 0.0F), max_x - rect.x);
    rect.height = std::min(std::max(rect.height, 0.0F), max_y - rect.y);
    return rect;
}

text::TextMetrics measure_label(const text::TextMeasurer& measurer, const std::string& text,
                                float font_size) {
    text::TextStyle style;
    style.font_size = font_size;
    style.white_space = text::WhiteSpace::NoWrap;
    text::TextConstraints constraints;
    constraints.wrap = false;
    return measurer.measure(text, style, constraints);
}

struct WrappedLine {
    std::string text;
    float width = 0.0F;
    float height = 0.0F;
};

// Greedy word wrap on ASCII spaces (the codebase's one word-separator definition) with hard
// breaks preserved, measured through the injected measurer so build stays deterministic for
// any measurer. A single word wider than `max_width` keeps its own overflowing line, like CSS
// overflow visible; an infinite or non-positive `max_width` never wraps.
std::vector<WrappedLine> wrap_lines(const text::TextMeasurer& measurer, const std::string& text,
                                    float font_size, float max_width) {
    std::vector<WrappedLine> lines;
    auto measure = [&](const std::string& slice) {
        const text::TextMetrics m = measure_label(measurer, slice, font_size);
        return WrappedLine{slice, std::isfinite(m.width) ? m.width : 0.0F,
                           std::isfinite(m.height) && m.height > 0.0F ? m.height : font_size};
    };
    const bool wraps = max_width > 0.0F && std::isfinite(max_width);
    std::size_t begin = 0;
    while (begin <= text.size()) {
        const std::size_t hard = text.find('\n', begin);
        const std::string paragraph =
            text.substr(begin, hard == std::string::npos ? std::string::npos : hard - begin);
        if (!wraps || paragraph.empty()) {
            lines.push_back(measure(paragraph));
        } else {
            std::string current;
            std::size_t word_begin = 0;
            while (word_begin <= paragraph.size()) {
                const std::size_t space = paragraph.find(' ', word_begin);
                const std::string word =
                    paragraph.substr(word_begin, space == std::string::npos ? std::string::npos
                                                                            : space - word_begin);
                if (!word.empty()) {
                    const std::string candidate = current.empty() ? word : current + " " + word;
                    if (current.empty()) {
                        current = word;
                    } else if (measure(candidate).width <= max_width) {
                        current = candidate;
                    } else {
                        lines.push_back(measure(current));
                        current = word;
                    }
                }
                if (space == std::string::npos) {
                    break;
                }
                word_begin = space + 1;
            }
            lines.push_back(measure(current));
        }
        if (hard == std::string::npos) {
            break;
        }
        begin = hard + 1;
    }
    return lines;
}

CompiledLabel make_label(const text::TextMeasurer& measurer, const std::string& text,
                         const rhi::Rect& bounds, FlowLabelAlign align, float font_size,
                         rhi::Color color, bool measure) {
    CompiledLabel label;
    label.text = text;
    label.font_size = font_size;
    label.color = color;
    if (text.empty()) {
        label.rect = {bounds.x, bounds.y, 0.0F, 0.0F};
        return label;
    }
    float width = 0.0F;
    float height = font_size;
    if (measure) {
        // Multiline (ADR-135 slice 23): wrap inside the bounds; only a multi-line result takes
        // the per-line path, so every label that fits on one line keeps the historical rect.
        std::vector<WrappedLine> wrapped;
        if (bounds.width > 0.0F && std::isfinite(bounds.width)) {
            wrapped = wrap_lines(measurer, text, font_size, bounds.width);
        }
        if (wrapped.size() > 1) {
            float total_height = 0.0F;
            float widest = 0.0F;
            for (const WrappedLine& line : wrapped) {
                total_height += line.height;
                widest = std::max(widest, line.width);
            }
            const float top = bounds.y + std::max(0.0F, (bounds.height - total_height) * 0.5F);
            float line_y = top;
            for (const WrappedLine& line : wrapped) {
                float line_x = bounds.x;
                if (align == FlowLabelAlign::Center) {
                    line_x = bounds.x + std::max(0.0F, (bounds.width - line.width) * 0.5F);
                } else if (align == FlowLabelAlign::End) {
                    line_x = bounds.x + std::max(0.0F, bounds.width - line.width);
                }
                CompiledLabelLine compiled;
                compiled.text = line.text;
                compiled.rect = {line_x, line_y, line.width, line.height};
                label.lines.push_back(std::move(compiled));
                line_y += line.height;
            }
            width = widest;
            height = total_height;
            // The whole-label rect is the union of the lines: x follows the widest line's
            // aligned origin so single-line consumers (task labels) see the ink bounds.
            label.rect = {label.lines.front().rect.x, top, width, height};
            if (align == FlowLabelAlign::Center) {
                label.rect.x = bounds.x + std::max(0.0F, (bounds.width - width) * 0.5F);
            } else if (align == FlowLabelAlign::End) {
                label.rect.x = bounds.x + std::max(0.0F, bounds.width - width);
            }
            return label;
        }
        const text::TextMetrics metrics = measure_label(measurer, text, font_size);
        width = std::isfinite(metrics.width) ? metrics.width : 0.0F;
        height =
            std::isfinite(metrics.height) && metrics.height > 0.0F ? metrics.height : font_size;
    }
    float x = bounds.x;
    if (align == FlowLabelAlign::Center) {
        x = bounds.x + std::max(0.0F, (bounds.width - width) * 0.5F);
    } else if (align == FlowLabelAlign::End) {
        x = bounds.x + std::max(0.0F, bounds.width - width);
    }
    const float y = bounds.y + std::max(0.0F, (bounds.height - height) * 0.5F);
    label.rect = {x, y, width, height};
    return label;
}

} // namespace

void measure_labels_and_cues(CompiledFlowFigure& out, const FlowFigureSpec& spec,
                             const std::unordered_map<FlowNodeId, std::size_t>& node_index,
                             const FlowFigureBuildOptions& options) {
    const FlowFigureTheme& theme = out.theme;
    const text::StubTextMeasurer stub;
    const text::TextMeasurer& measurer = options.measurer != nullptr ? *options.measurer : stub;

    out.node_labels.reserve(out.nodes.size());
    for (const FlowNodeSpec& node : out.nodes) {
        const rhi::Color color = node.label_color.has_value() ? *node.label_color : theme.node_text;
        out.node_labels.push_back(make_label(measurer, node.label, node.box, node.label_align,
                                             theme.font_size, color, options.measure_text));
    }

    out.task_labels.reserve(out.tasks.size());
    for (const CompiledTask& task : out.tasks) {
        // Colour follows the dot: the task's own colour when authored, else the theme task
        // colour, so a default-white dot gets a readable default label on the figure ground.
        const rhi::Color color = task.spec.color.has_value() ? *task.spec.color : theme.node_text;
        CompiledLabel label;
        label.text = task.spec.label;
        label.font_size = theme.font_size;
        label.color = color;
        label.rect = {0.0F, 0.0F, 0.0F, theme.font_size};
        if (options.measure_text && !task.spec.label.empty()) {
            const text::TextMetrics metrics =
                measure_label(measurer, task.spec.label, theme.font_size);
            label.rect.width = std::isfinite(metrics.width) ? metrics.width : 0.0F;
            label.rect.height = std::isfinite(metrics.height) && metrics.height > 0.0F
                                    ? metrics.height
                                    : theme.font_size;
        }
        out.task_labels.push_back(std::move(label));
    }

    out.cues.reserve(spec.cues.size());
    for (const FlowCueSpec& cue_spec : spec.cues) {
        CompiledCue cue;
        cue.spec = cue_spec;
        PointF anchor = cue_spec.position;
        if (cue_spec.target != kNoFlowNode) {
            const rhi::Rect& box = out.nodes[node_index.at(cue_spec.target)].box;
            const PointF c = centre(box);
            switch (cue_spec.placement) {
            case FlowCuePlacement::Above:
                anchor = {c.x, box.y};
                break;
            case FlowCuePlacement::Below:
                anchor = {c.x, box.bottom()};
                break;
            case FlowCuePlacement::Left:
                anchor = {box.x, c.y};
                break;
            case FlowCuePlacement::Right:
                anchor = {box.right(), c.y};
                break;
            }
        }
        float text_w = 0.0F;
        float text_h = theme.font_size;
        const float pad_x = 8.0F;
        const float pad_y = 4.0F;
        if (options.measure_text && !cue_spec.text.empty()) {
            // Cues wrap too (slice 23): the content column is capped so the bubble never
            // exceeds the figure width; shorter text measures exactly as the old nowrap path.
            const float cap =
                out.size.width > 0U
                    ? std::max(0.0F, static_cast<float>(out.size.width) - pad_x * 2.0F)
                    : std::numeric_limits<float>::infinity();
            const std::vector<WrappedLine> lines =
                wrap_lines(measurer, cue_spec.text, theme.font_size, cap);
            float wrapped_h = 0.0F;
            for (const WrappedLine& line : lines) {
                text_w = std::max(text_w, line.width);
                wrapped_h += line.height;
            }
            if (wrapped_h > 0.0F) {
                text_h = wrapped_h;
            }
        }
        float bubble_x = anchor.x - (text_w + pad_x * 2.0F) * 0.5F;
        float bubble_y = anchor.y - (text_h + pad_y * 2.0F);
        switch (cue_spec.placement) {
        case FlowCuePlacement::Above:
            break;
        case FlowCuePlacement::Below:
            bubble_x = anchor.x - (text_w + pad_x * 2.0F) * 0.5F;
            bubble_y = anchor.y;
            break;
        case FlowCuePlacement::Left:
            bubble_x = anchor.x - (text_w + pad_x * 2.0F);
            bubble_y = anchor.y - (text_h + pad_y * 2.0F) * 0.5F;
            break;
        case FlowCuePlacement::Right:
            bubble_x = anchor.x;
            bubble_y = anchor.y - (text_h + pad_y * 2.0F) * 0.5F;
            break;
        }
        cue.bubble = clamp_rect({bubble_x, bubble_y, text_w + pad_x * 2.0F, text_h + pad_y * 2.0F},
                                out.size);
        cue.text = make_label(measurer, cue_spec.text, cue.bubble, FlowLabelAlign::Center,
                              theme.font_size, theme.cue_text, options.measure_text);
        out.cues.push_back(std::move(cue));
    }
}

} // namespace tessera::ui::figure

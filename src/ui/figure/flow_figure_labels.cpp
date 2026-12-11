// SPDX-License-Identifier: MIT

#include "flow_figure_internal.hpp"

#include <algorithm>
#include <cmath>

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
        if (options.measure_text && !cue_spec.text.empty()) {
            const text::TextMetrics metrics =
                measure_label(measurer, cue_spec.text, theme.font_size);
            text_w = std::isfinite(metrics.width) ? metrics.width : 0.0F;
            text_h = std::isfinite(metrics.height) && metrics.height > 0.0F ? metrics.height
                                                                            : theme.font_size;
        }
        const float pad_x = 8.0F;
        const float pad_y = 4.0F;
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

// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_companion_text.hpp"
#include "tessera/ui/chart/tree_chart_text.hpp"

#include <algorithm>

namespace tessera::ui::chart {

std::vector<ChartTextRun> tree_text_runs(std::span<const rendering::rhi::Rect> rects,
                                         std::span<const std::uint8_t> visible,
                                         std::span<const std::string_view> labels,
                                         const TreeTextOptions& o, const ChartTextContext& context,
                                         const ChartTextPalette& palette) {
    std::vector<ChartTextRun> runs;
    if (context.backend == nullptr || !(o.scale > 0.0f)) {
        return runs;
    }
    const float cs = context.scale > 0.0f ? context.scale : 1.0f;
    const float zoom = o.scale * cs;
    const float px = o.font_size * zoom;
    if (px < o.min_px) {
        return runs;
    }
    const float ascent = context.backend->ascent(px);
    const float descent = context.backend->descent(px);
    const bool cull = o.viewport_width > 0.0f && o.viewport_height > 0.0f;
    const std::size_t count = std::min(rects.size(), labels.size());
    for (std::size_t i = 0; i < count; ++i) {
        if (labels[i].empty() || (!visible.empty() && (i >= visible.size() || visible[i] == 0))) {
            continue;
        }
        const rendering::rhi::Rect& r = rects[i];
        const float x = (r.x * o.scale + o.tx) * cs;
        const float y = (r.y * o.scale + o.ty) * cs;
        const float w = r.width * zoom;
        const float h = r.height * zoom;
        if (cull && (x + w < 0.0f || y + h < 0.0f || x > o.viewport_width * cs ||
                     y > o.viewport_height * cs)) {
            continue;
        }
        std::string text = chart_text_fit(*context.backend, std::string(labels[i]), px,
                                          w - 2.0f * o.padding * zoom);
        if (text.empty() || h < ascent + descent) {
            continue;
        }
        runs.push_back(chart_text_run(std::move(text), px, x + 0.5f * w,
                                      y + 0.5f * h + 0.5f * (ascent - descent),
                                      ChartTextAnchor::Middle, palette.text));
    }
    return runs;
}

std::vector<std::string> tree_node_lines(std::string_view label, std::uint32_t level,
                                         std::size_t children) {
    std::vector<std::string> lines;
    lines.emplace_back(label);
    lines.push_back("Level " + std::to_string(level + 1));
    lines.push_back(children == 0
                        ? "No children"
                        : std::to_string(children) + (children == 1 ? " child" : " children"));
    return lines;
}

} // namespace tessera::ui::chart

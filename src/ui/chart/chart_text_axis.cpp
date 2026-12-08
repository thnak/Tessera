// SPDX-License-Identifier: MIT
//
// Axis labels of chart text: trimming to a band, the rotated footprint, and the uniform-stride
// skipping that keeps neighbouring labels from touching. Pure given a ChartTextBackend.

#include "chart_text_internal.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart::detail {
namespace {

constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
constexpr std::string_view kEllipsis = "\xE2\x80\xA6";

} // namespace

TextMetrics text_metrics(const ChartTextBackend& backend, float px) {
    TextMetrics m;
    m.ascent = backend.ascent(px);
    m.descent = backend.descent(px);
    m.line = m.ascent + m.descent;
    return m;
}

std::string fit_label(const ChartTextBackend& backend, const std::string& text, float px, bool trim,
                      int max_length, float max_width) {
    std::string base = text;
    bool cut = false;
    if (max_length > 0 && chart_utf8_length(base) > static_cast<std::size_t>(max_length)) {
        base = std::string(chart_utf8_prefix(base, static_cast<std::size_t>(max_length)));
        cut = true;
    }
    const auto with_ellipsis = [&](std::size_t keep) {
        return std::string(chart_utf8_prefix(base, keep)) + std::string(kEllipsis);
    };
    if (!trim || max_width <= 0.0f ||
        backend.width(cut ? with_ellipsis(chart_utf8_length(base)) : base, px) <= max_width) {
        return cut ? with_ellipsis(chart_utf8_length(base)) : base;
    }
    for (std::size_t keep = chart_utf8_length(base); keep > 0; --keep) {
        std::string candidate = with_ellipsis(keep - 1);
        if (backend.width(candidate, px) <= max_width || keep == 1) {
            return candidate;
        }
    }
    return std::string(kEllipsis);
}

AxisPlan prepare_axis(const ChartTextBackend& backend, const ChartAxisLabels& labels,
                      const ChartAxisLabelOptions& options, bool axis_show, float scale,
                      float extent, bool bottom) {
    AxisPlan plan;
    plan.px = options.font_size * scale;
    plan.metrics = text_metrics(backend, plan.px);
    plan.shown = axis_show && options.show && !labels.labels.empty();
    if (!plan.shown) {
        return plan;
    }
    const std::size_t n = labels.labels.size();
    if (bottom) {
        plan.rotation = std::clamp(options.rotate, -90.0f, 90.0f);
    }
    // A horizontal category label may use its band; rotated text runs across bands, and every
    // other label is limited only by max_length (the left axis passes its own cap as the extent).
    float limit = 0.0f;
    if (!bottom) {
        limit = extent;
    } else if (labels.category && plan.rotation == 0.0f) {
        limit = extent / static_cast<float>(n);
    }
    plan.labels.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        PreparedLabel label;
        label.text =
            fit_label(backend, labels.labels[i], plan.px, options.trim, options.max_length, limit);
        label.width = backend.width(label.text, plan.px);
        label.position = i < labels.positions.size()
                             ? labels.positions[i]
                             : (static_cast<float>(i) + 0.5f) / static_cast<float>(n);
        plan.max_width = std::max(plan.max_width, label.width);
        plan.labels.push_back(std::move(label));
    }
    return plan;
}

float bottom_labels_height(const AxisPlan& plan, float gap) {
    if (!plan.shown) {
        return 0.0f;
    }
    const float r = plan.rotation * kDegToRad;
    return gap + std::fabs(std::sin(r)) * plan.max_width +
           std::fabs(std::cos(r)) * plan.metrics.line;
}

float left_labels_width(const AxisPlan& plan, float gap) {
    return plan.shown ? gap + plan.max_width : 0.0f;
}

std::vector<std::size_t> visible_labels(const AxisPlan& plan, bool bottom, bool hide_overlapping,
                                        float axis_start, float axis_extent, float gap) {
    const std::size_t n = plan.labels.size();
    std::vector<std::size_t> all(n);
    for (std::size_t i = 0; i < n; ++i) {
        all[i] = i;
    }
    if (!hide_overlapping || n < 2) {
        return all;
    }
    const float r = plan.rotation * kDegToRad;
    const float sin_r = std::fabs(std::sin(r));
    const float cos_r = std::fabs(std::cos(r));
    const auto interval = [&](std::size_t i) {
        const PreparedLabel& label = plan.labels[i];
        const float c = axis_start + label.position * axis_extent;
        if (!bottom) {
            return std::pair{c - plan.metrics.line * 0.5f, c + plan.metrics.line * 0.5f};
        }
        const float eff = cos_r * label.width + sin_r * plan.metrics.line;
        if (plan.rotation < 0.0f) {
            return std::pair{c - eff, c};
        }
        return plan.rotation > 0.0f ? std::pair{c, c + eff}
                                    : std::pair{c - eff * 0.5f, c + eff * 0.5f};
    };
    for (std::size_t stride = 1; stride < n; ++stride) {
        std::vector<std::pair<float, float>> spans;
        for (std::size_t i = 0; i < n; i += stride) {
            spans.push_back(interval(i));
        }
        std::ranges::sort(spans);
        bool clear = true;
        for (std::size_t i = 1; i < spans.size() && clear; ++i) {
            clear = spans[i].first >= spans[i - 1].second + gap;
        }
        if (clear) {
            std::vector<std::size_t> kept;
            for (std::size_t i = 0; i < n; i += stride) {
                kept.push_back(i);
            }
            return kept;
        }
    }
    return {0};
}

} // namespace tessera::ui::chart::detail

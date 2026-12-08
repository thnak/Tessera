// SPDX-License-Identifier: MIT
//
// Funnel and pyramid layout (chart_polar.hpp): a vertical stack of trapezoids centred on the plot.
// A funnel's widths follow the values and its heights are equal; a pyramid is a triangle cut into
// segments whose heights follow the values.

#include "chart_polar_internal.hpp"

namespace tessera::ui::chart::detail {

namespace {

PolarMark segment(std::size_t i, double raw, bool hidden, float cx, float y) {
    PolarMark m;
    m.kind = PolarMarkKind::Segment;
    m.index = i;
    m.hidden = hidden;
    m.value = raw;
    m.rect = {cx, y, 0.0f, 0.0f};
    m.anchor = {cx, y};
    return m;
}

} // namespace

void layout_polar_stack(PolarLayout& l, const ChartSpec& spec, const PolarLayoutParams& p) {
    const ChartOptions& o = spec.options;
    const PolarValues values = polar_point_values(spec, true);
    const std::size_t n = values.size.size();
    if (n == 0) {
        return;
    }
    const bool pyramid = spec.type == ChartType::Pyramid;
    const float inset = 2.0f * p.scale;
    const float width = std::max(p.plot.width - 2.0f * inset, 1.0f);
    const float height = std::max(p.plot.height - 2.0f * inset, 1.0f);
    const float cx = p.plot.x + 0.5f * p.plot.width;
    const float top = p.plot.y + inset;
    const float gap = o.polar.segment_gap * p.scale;

    std::size_t visible = 0;
    double largest = 0.0;
    double total = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        if (!polar_is_hidden(p.hidden, i)) {
            ++visible;
            largest = std::max(largest, values.size[i]);
            total += values.size[i];
        }
    }
    l.visible_items = visible;
    l.domain_min = 0.0;
    l.domain_max = pyramid ? total : largest;
    l.center = {cx, top + 0.5f * height};
    l.outer_radius = 0.5f * width;
    const float usable =
        std::max(height - gap * static_cast<float>(visible > 0 ? visible - 1 : 0), 1.0f);

    // Pass one: the top y and height of every visible segment.
    std::vector<float> ys(n, top);
    std::vector<float> hs(n, 0.0f);
    float y = top;
    for (std::size_t i = 0; i < n; ++i) {
        if (polar_is_hidden(p.hidden, i)) {
            ys[i] = y;
            continue;
        }
        const float share = pyramid
                                ? (total > 0.0 ? static_cast<float>(values.size[i] / total) : 0.0f)
                                : 1.0f / static_cast<float>(visible);
        hs[i] = usable * share;
        ys[i] = y;
        y += hs[i] + gap;
    }

    // Widths. A funnel segment's top follows its value, its bottom the next visible segment's top
    // (Trapezoids) or its own (Bars), the last one narrowing by neck_ratio. A pyramid follows the
    // triangle: half the width at the bottom of the stack, none at the apex.
    std::vector<std::size_t> shown;
    for (std::size_t i = 0; i < n; ++i) {
        if (!polar_is_hidden(p.hidden, i)) {
            shown.push_back(i);
        }
    }
    const auto funnel_top = [&](std::size_t i) {
        return largest > 0.0 ? width * static_cast<float>(values.size[i] / largest) : 0.0f;
    };
    for (std::size_t i = 0; i < n; ++i) {
        PolarMark m = segment(i, values.raw[i], polar_is_hidden(p.hidden, i), cx, ys[i]);
        if (!m.hidden) {
            float top_w = 0.0f;
            float bottom_half = 0.0f;
            if (pyramid) {
                const float half = 0.5f * width;
                const float t0 = (ys[i] - top) / height;
                const float t1 = (ys[i] + hs[i] - top) / height;
                top_w = 2.0f * half * std::clamp(t0, 0.0f, 1.0f);
                bottom_half = half * std::clamp(t1, 0.0f, 1.0f);
            } else {
                top_w = funnel_top(i);
                bottom_half = 0.5f * top_w;
                if (o.polar.funnel_style == ChartFunnelStyle::Trapezoids) {
                    const auto it = std::ranges::find(shown, i);
                    const bool last = it == shown.end() - 1;
                    bottom_half =
                        last ? 0.5f * top_w * o.polar.neck_ratio : 0.5f * funnel_top(*(it + 1));
                }
            }
            m.rect = {cx - 0.5f * top_w, ys[i], top_w, hs[i]};
            m.bottom_half = bottom_half;
            m.fraction =
                pyramid ? (total > 0.0 ? static_cast<float>(values.size[i] / total) : 0.0f)
                        : (largest > 0.0 ? static_cast<float>(values.size[i] / largest) : 0.0f);
            m.anchor = {cx, ys[i] + 0.5f * hs[i]};
        }
        l.marks.push_back(m);
    }
}

} // namespace tessera::ui::chart::detail

// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_scatter_layout.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

std::vector<ChartScatterMark> layout_scatter(const ChartScatterLayoutInput& in) {
    std::vector<ChartScatterMark> out;
    if (!(in.plot.width > 0.0f) || !(in.plot.height > 0.0f) || !(in.x_max > in.x_min) ||
        !(in.y_max > in.y_min)) {
        return out;
    }
    double size_min = in.size_min;
    double size_max = in.size_max;
    if (!(size_max > size_min)) {
        size_min = 0.0;
        size_max = 0.0;
        bool any = false;
        for (const ChartScatterPoint& p : in.points) {
            if (std::isfinite(p.z)) {
                size_min = any ? std::min(size_min, p.z) : p.z;
                size_max = any ? std::max(size_max, p.z) : p.z;
                any = true;
            }
        }
    }
    out.reserve(in.points.size());
    for (std::size_t i = 0; i < in.points.size(); ++i) {
        const ChartScatterPoint& p = in.points[i];
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || p.x < in.x_min || p.x > in.x_max ||
            p.y < in.y_min || p.y > in.y_max) {
            continue;
        }
        const double tx = (p.x - in.x_min) / (in.x_max - in.x_min);
        const double ty = (p.y - in.y_min) / (in.y_max - in.y_min);
        float radius = in.min_radius;
        if (std::isfinite(p.z) && size_max > size_min) {
            const double t = std::clamp((p.z - size_min) / (size_max - size_min), 0.0, 1.0);
            // sqrt keeps the circle's area, not its radius, proportional to the size.
            radius =
                in.min_radius + (in.max_radius - in.min_radius) * static_cast<float>(std::sqrt(t));
        }
        ChartScatterMark m;
        m.center = {in.plot.x + static_cast<float>(tx) * in.plot.width,
                    in.plot.bottom() - static_cast<float>(ty) * in.plot.height};
        m.radius = radius;
        m.index = i;
        out.push_back(m);
    }
    return out;
}

} // namespace tessera::ui::chart

// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_heatmap.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tessera::ui::chart {

namespace path = tessera::rendering::path;
using tessera::rendering::rhi::Rect;

namespace {

void add(HeatmapLayout& out, std::string_view code, std::string where, std::string message) {
    out.diagnostics.push_back({code, std::move(where), std::move(message)});
}

} // namespace

path::Rgba8 heatmap_color(const HeatmapScale& scale, double value, double min, double max,
                          std::size_t* range_out) noexcept {
    if (range_out != nullptr) {
        *range_out = kMatrixNone;
    }
    if (!std::isfinite(value)) {
        return scale.no_data;
    }
    if (scale.use_ranges) {
        for (std::size_t i = 0; i < scale.ranges.size(); ++i) {
            const HeatmapRange& r = scale.ranges[i];
            if (value >= r.from && value <= r.to) {
                if (range_out != nullptr) {
                    *range_out = i;
                }
                return r.color;
            }
        }
        return scale.no_data; // outside every range
    }
    const double span = max - min;
    float t = 0.5f; // a flat extent has no order: the middle of the scale
    if (span > 0.0) {
        t = static_cast<float>(std::clamp((value - min) / span, 0.0, 1.0));
    }
    return scale.reverse ? matrix_mix(scale.high, scale.low, t)
                         : matrix_mix(scale.low, scale.high, t);
}

HeatmapLayout layout_heatmap(const HeatmapData& data, const HeatmapScale& scale, const Rect& grid,
                             float gap) {
    HeatmapLayout out;
    out.grid = grid;
    std::size_t cols = data.columns.size();
    for (const auto& row : data.values) {
        cols = std::max(cols, row.size());
    }
    const std::size_t rows = std::max(data.rows.size(), data.values.size());
    if (rows == 0 || cols == 0) {
        add(out, kMatrixData, "values", "the heatmap has no rows or no columns");
        return out;
    }
    if (rows > kMaxHeatmapCells || cols > kMaxHeatmapCells || rows * cols > kMaxHeatmapCells) {
        add(out, kMatrixData, "values",
            "the heatmap has more than 250000 cells; none are laid out");
        return out;
    }
    out.rows = rows;
    out.columns = cols;

    double lo = std::numeric_limits<double>::infinity();
    double hi = -std::numeric_limits<double>::infinity();
    std::size_t bad = 0;
    for (std::size_t r = 0; r < data.values.size(); ++r) {
        for (std::size_t c = 0; c < data.values[r].size(); ++c) {
            const double v = data.values[r][c];
            if (!std::isfinite(v)) {
                ++bad;
                continue;
            }
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
    }
    if (bad > 0) {
        add(out, kMatrixData, "values", "non-finite values are drawn as no-data cells");
    }
    if (!(lo <= hi)) {
        lo = 0.0;
        hi = 1.0;
    }
    if (scale.min && std::isfinite(*scale.min)) {
        lo = *scale.min;
    }
    if (scale.max && std::isfinite(*scale.max)) {
        hi = *scale.max;
    }
    if (lo > hi) {
        add(out, kMatrixScale, "scale.min", "the scale min is above its max; they are swapped");
        std::swap(lo, hi);
    }
    for (std::size_t i = 0; i < scale.ranges.size(); ++i) {
        const HeatmapRange& r = scale.ranges[i];
        if (!(std::isfinite(r.from) && std::isfinite(r.to) && r.from <= r.to)) {
            add(out, kMatrixScale, "scale.ranges[" + std::to_string(i) + "]",
                "a range needs finite from <= to; it matches nothing");
        }
    }
    if (scale.use_ranges && scale.ranges.empty()) {
        add(out, kMatrixScale, "scale.ranges", "use_ranges is set but no range is given");
    }
    out.min = lo;
    out.max = hi;

    const float cw = grid.width / static_cast<float>(cols);
    const float ch = grid.height / static_cast<float>(rows);
    const float inset =
        std::isfinite(gap) ? std::clamp(gap, 0.0f, std::min(cw, ch) * 0.5f) * 0.5f : 0.0f;
    out.cells.resize(rows * cols);
    for (std::size_t r = 0; r < rows; ++r) {
        for (std::size_t c = 0; c < cols; ++c) {
            HeatmapCell& cell = out.cells[r * cols + c];
            cell.row = r;
            cell.column = c;
            const bool present = r < data.values.size() && c < data.values[r].size();
            cell.value = present ? data.values[r][c] : 0.0;
            cell.has_value = present && std::isfinite(cell.value);
            cell.rect = Rect{grid.x + static_cast<float>(c) * cw + inset,
                             grid.y + static_cast<float>(r) * ch + inset, cw - 2.0f * inset,
                             ch - 2.0f * inset};
            const double span = hi - lo;
            cell.t = cell.has_value
                         ? (span > 0.0 ? static_cast<float>((cell.value - lo) / span) : 0.5f)
                         : 0.0f;
            cell.color = heatmap_color(scale, cell.has_value ? cell.value : std::nan(""), lo, hi,
                                       &cell.range);
        }
    }
    return out;
}

std::size_t heatmap_cell_at(const HeatmapLayout& layout, path::PointF point) noexcept {
    if (layout.columns == 0 || !layout.grid.contains(point.x, point.y)) {
        return kMatrixNone;
    }
    const float cw = layout.grid.width / static_cast<float>(layout.columns);
    const float ch = layout.grid.height / static_cast<float>(layout.rows);
    const auto c =
        std::min(layout.columns - 1, static_cast<std::size_t>((point.x - layout.grid.x) / cw));
    const auto r =
        std::min(layout.rows - 1, static_cast<std::size_t>((point.y - layout.grid.y) / ch));
    const std::size_t index = r * layout.columns + c;
    return layout.cells[index].rect.contains(point.x, point.y) ? index : kMatrixNone;
}

std::vector<std::size_t> heatmap_cells_in_range(const HeatmapLayout& layout, std::size_t range) {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < layout.cells.size(); ++i) {
        if (layout.cells[i].range == range) {
            out.push_back(i);
        }
    }
    return out;
}

} // namespace tessera::ui::chart

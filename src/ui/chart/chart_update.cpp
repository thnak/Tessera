// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_update.hpp"

#include <algorithm>
#include <utility>

namespace tessera::ui::chart {
namespace {

template<typename T> void drop_front(std::vector<T>& v, std::size_t keep) {
    if (v.size() > keep) {
        v.erase(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() - keep));
    }
}

} // namespace

ChartSpec chart_with_series(ChartSpec spec, std::vector<ChartSeriesSpec> series) {
    spec.series = std::move(series);
    return spec;
}

ChartSpec chart_with_options(ChartSpec spec, const ChartOptions& options) {
    spec.options = options;
    return spec;
}

std::optional<ChartSpec> chart_with_appended(ChartSpec spec, const ChartAppend& append) {
    if (append.series >= spec.series.size() ||
        (append.values.empty() && append.points.empty() && append.categories.empty())) {
        return std::nullopt;
    }
    ChartSeriesSpec& target = spec.series[append.series];
    target.data.insert(target.data.end(), append.values.begin(), append.values.end());
    target.points.insert(target.points.end(), append.points.begin(), append.points.end());
    spec.options.xaxis.categories.insert(spec.options.xaxis.categories.end(),
                                         append.categories.begin(), append.categories.end());
    if (append.max_points > 0) {
        const bool scatter = spec.type == ChartType::Scatter || spec.type == ChartType::Bubble;
        if (scatter) {
            drop_front(target.points, append.max_points);
        } else {
            // The shared axis slides by however far the longest series is over the window; every
            // series (and the names) drops that many from the left so the positions stay aligned.
            std::size_t longest = spec.options.xaxis.categories.size();
            for (const ChartSeriesSpec& s : spec.series) {
                longest = std::max(longest, s.data.size());
            }
            const std::size_t drop = longest > append.max_points ? longest - append.max_points : 0;
            for (ChartSeriesSpec& s : spec.series) {
                drop_front(s.data, s.data.size() > drop ? s.data.size() - drop : 0);
            }
            drop_front(spec.options.xaxis.categories,
                       spec.options.xaxis.categories.size() > drop
                           ? spec.options.xaxis.categories.size() - drop
                           : 0);
        }
    }
    return spec;
}

} // namespace tessera::ui::chart

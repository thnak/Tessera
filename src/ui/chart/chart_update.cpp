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
    if (!chart_append_in_place(spec, append)) {
        return std::nullopt;
    }
    return spec;
}

bool chart_append_in_place(ChartSpec& spec, const ChartAppend& append, ChartAppendEffect* fx) {
    if (append.series >= spec.series.size() ||
        (append.values.empty() && append.points.empty() && append.categories.empty())) {
        return false;
    }
    ChartSeriesSpec& target = spec.series[append.series];
    // The pre-append lengths are the first new index of each kind and the size the window
    // arithmetic below reads (it runs on the already-grown vectors, as the pure form did).
    const ChartAppendEffect effect{
        append.series,
        spec.type == ChartType::Scatter || spec.type == ChartType::Bubble ? target.points.size()
                                                                          : target.data.size(),
        append.values.size() + append.points.size(), 0, append.categories.size()};
    target.data.insert(target.data.end(), append.values.begin(), append.values.end());
    target.points.insert(target.points.end(), append.points.begin(), append.points.end());
    spec.options.xaxis.categories.insert(spec.options.xaxis.categories.end(),
                                         append.categories.begin(), append.categories.end());
    std::size_t dropped = 0;
    if (append.max_points > 0) {
        const bool scatter = spec.type == ChartType::Scatter || spec.type == ChartType::Bubble;
        if (scatter) {
            dropped = target.points.size() > append.max_points
                          ? target.points.size() - append.max_points
                          : 0;
            drop_front(target.points, append.max_points);
        } else {
            // The shared axis slides by however far the longest series is over the window; every
            // series (and the names) drops that many from the left so the positions stay aligned.
            std::size_t longest = spec.options.xaxis.categories.size();
            for (const ChartSeriesSpec& s : spec.series) {
                longest = std::max(longest, s.data.size());
            }
            dropped = longest > append.max_points ? longest - append.max_points : 0;
            for (ChartSeriesSpec& s : spec.series) {
                drop_front(s.data, s.data.size() > dropped ? s.data.size() - dropped : 0);
            }
            drop_front(spec.options.xaxis.categories,
                       spec.options.xaxis.categories.size() > dropped
                           ? spec.options.xaxis.categories.size() - dropped
                           : 0);
        }
    }
    if (fx != nullptr) {
        *fx = effect;
        fx->dropped = dropped;
    }
    return true;
}

} // namespace tessera::ui::chart

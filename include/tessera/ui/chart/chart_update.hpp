// SPDX-License-Identifier: MIT
//
// The dynamic update API of an options chart (docs/design/chart-update-api.md): updateSeries,
// updateOptions and appendData of ApexCharts as pure functions on the options record. The record
// is the state; a change is a new spec. OptionsChartRaster::update_series / update_options /
// append_data call these and hand the result to set_spec, which tweens the drawn items to it by
// stable key (animate) or snaps (not). Developer C++ that owns the spec itself (ChartSurface::
// set_spec) calls these and passes the result on.
//
// Semantics:
//   chart_with_series   replaces every series, keeps the options. Items match by their source
//                       index (series * stride + category), so a series that keeps its index keeps
//                       its bars and a longer series grows new items in at the right.
//   chart_with_options  replaces the options (title, colours, scale, fill, animations, ...), keeps
//                       the series. A changed axis range or stacking tweens the bars to their new
//                       geometry like a data change does.
//   chart_with_appended appends values (category charts) or points (scatter, bubble) to one
//                       series, with the category names for the new positions. max_points turns
//                       it into a sliding window: the shared axis slides by however far the
//                       longest series is over the window, and every series (category charts, so
//                       the positions stay aligned; a shorter series is left with a gap at the
//                       right) and the category names drop that many from the left. A scatter
//                       window keeps the newest max_points of the target series. The drawn
//                       items are matched by index, so a window slide morphs each bar to its
//                       left neighbour's value rather than scrolling; developers that want a
//                       scroll use the streaming LineChart (ChartSeriesRing).

#pragma once

#include "tessera/ui/chart/chart_options.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace tessera::ui::chart {

struct ChartAppend {
    std::size_t series = 0;
    std::vector<double> values;            // bar, line, area: appended to series.data
    std::vector<ChartScatterPoint> points; // scatter, bubble: appended to series.points
    std::vector<std::string> categories;   // names of the new positions, when the axis has names
    std::size_t max_points = 0;            // 0 grows without bound; otherwise the window length
};

[[nodiscard]] ChartSpec chart_with_series(ChartSpec spec, std::vector<ChartSeriesSpec> series);
[[nodiscard]] ChartSpec chart_with_options(ChartSpec spec, const ChartOptions& options);
// nullopt when `append.series` is out of range or the append carries nothing.
[[nodiscard]] std::optional<ChartSpec> chart_with_appended(ChartSpec spec,
                                                           const ChartAppend& append);

// What one append changed, so a holder of the spec (OptionsChartRaster) can rebuild only the
// affected range instead of every item: `series` is the appended series (the only one whose data
// grows), `first` the first new index in it, `count` how many items were added, and `dropped` how
// many leading items a max_points window removed (every series, and the category names, lost them,
// so a window slide is a full rebuild by design). `categories` counts the names appended.
struct ChartAppendEffect {
    std::size_t series = 0;
    std::size_t first = 0;
    std::size_t count = 0;
    std::size_t dropped = 0;
    std::size_t categories = 0;
    [[nodiscard]] bool empty() const noexcept {
        return count == 0 && categories == 0 && dropped == 0;
    }
};

// chart_with_appended without the copy: appends to `spec` in place and reports what changed.
// False, with `spec` untouched, when the append is refused (series out of range, carries nothing)
// exactly as chart_with_appended would refuse it. The mutation is the same one the pure function
// performs, so both give the same spec.
[[nodiscard]] bool chart_append_in_place(ChartSpec& spec, const ChartAppend& append,
                                         ChartAppendEffect* effect = nullptr);

} // namespace tessera::ui::chart

// SPDX-License-Identifier: MIT
//
// Keyboard navigation of data points (docs/design/chart-interaction.md section 7), a Tessera
// addition: a roving focus over the (series, point) grid of a chart. Pure state plus text: the
// focused point's label is the live-region announcement, and children() lists the points around
// the focus as accessibility children (a label and bounds in raster pixels), capped so a big chart
// does not flood the tree.
//
//   Left / Right   previous / next point in the series (no wrap; gaps are skipped)
//   Up / Down      the same point index in the previous / next series
//   Home / End     first / last point of the series
//   Enter / Space  activate (the owner toggles the data point selection)
//   Escape         clears the focus

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace tessera::ui::chart {

enum class ChartKey : std::uint8_t { Left, Right, Up, Down, Home, End, Enter, Space, Escape };

struct ChartKeyNavResult {
    bool handled = false;   // the key means something to the chart
    bool moved = false;     // the focus changed (announce it)
    bool activated = false; // Enter or Space on a focused point
};

struct ChartFocus {
    std::size_t series = 0;
    std::size_t index = 0;
    bool operator==(const ChartFocus&) const = default;
};

struct ChartKeyNavChild {
    ChartFocus point;
    std::string label;
    rendering::rhi::Rect bounds; // raster pixels; empty when the point is not drawn
    bool focused = false;
};

inline constexpr std::size_t kMaxChartKeyNavChildren = 24;

class ChartKeyNav {
public:
    // Applies `key` over the points of `spec`. With no focus yet an arrow, Home or End focuses
    // the first point of the first series.
    ChartKeyNavResult key(const ChartSpec& spec, ChartKey key);
    bool set_focus(const ChartSpec& spec, std::size_t series, std::size_t index);
    void clear() noexcept {
        focus_.reset();
    }
    // Drops a focus that no longer names a point (the spec changed).
    void validate(const ChartSpec& spec);
    [[nodiscard]] const std::optional<ChartFocus>& focus() const noexcept {
        return focus_;
    }

private:
    std::optional<ChartFocus> focus_;
};

// "Sales, Q2: 20" (scatter: "Sales, point 3: (3, 4.5)"); empty for a point that does not exist.
[[nodiscard]] std::string chart_point_label(const ChartSpec& spec, std::size_t series,
                                            std::size_t index);
// The number of points of a series: categories (bar, line, area) or scatter points.
[[nodiscard]] std::size_t chart_point_count(const ChartSpec& spec, std::size_t series) noexcept;
// The drawn bounds of a point in the scene, or an empty rect.
[[nodiscard]] rendering::rhi::Rect chart_point_bounds(const ChartSpec& spec,
                                                      const OptionsChartScene& scene,
                                                      std::size_t series, std::size_t index);
// At most `max` children centred on the focus (or the first points when nothing is focused).
[[nodiscard]] std::vector<ChartKeyNavChild>
chart_keynav_children(const ChartSpec& spec, const OptionsChartScene& scene,
                      const std::optional<ChartFocus>& focus,
                      std::size_t max = kMaxChartKeyNavChildren);

} // namespace tessera::ui::chart

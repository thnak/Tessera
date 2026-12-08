// SPDX-License-Identifier: MIT
//
// Legend model of an options chart (docs/design/chart-interaction.md section 4): which series are
// hidden and which one is highlighted by a hover. Pure state. apply_legend() turns the full spec
// into the spec to draw by filtering the series list before layout, keeping each remaining
// series' colour and dimming the others while one is highlighted. The legend itself is drawn by
// the host from legend_items() (text content is data).

#pragma once

#include "tessera/ui/chart/chart_options.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace tessera::ui::chart {

class ChartLegendState {
public:
    ChartLegendState() = default;
    explicit ChartLegendState(std::size_t series_count)
        : hidden_(series_count, false) {}

    // Follows a series count change: new series are shown, the highlight is dropped when stale.
    void resize(std::size_t series_count);
    [[nodiscard]] std::size_t size() const noexcept {
        return hidden_.size();
    }
    [[nodiscard]] bool hidden(std::size_t series) const noexcept {
        return series < hidden_.size() && hidden_[series];
    }
    [[nodiscard]] std::size_t visible_count() const noexcept;

    // Flips a series. The last visible series cannot be hidden (an empty chart has no layout), so
    // that request, and an index out of range, return false.
    bool toggle(std::size_t series);
    bool set_hidden(std::size_t series, bool hidden);
    bool show_all();

    // Hover highlight: the series stays at full strength and the others dim. False when nothing
    // changed.
    bool highlight(std::size_t series);
    bool clear_highlight();
    [[nodiscard]] std::optional<std::size_t> highlighted() const noexcept {
        return highlighted_;
    }

private:
    std::vector<bool> hidden_;
    std::optional<std::size_t> highlighted_;
};

struct ChartLegendItem {
    std::size_t series = 0; // index in the full spec
    std::string name;       // the series name, or "Series N" when empty
    rendering::path::Rgba8 color;
    bool hidden = false;
    bool highlighted = false;
};

// One item per series of `spec`, in order, with the palette colour the series draws in.
[[nodiscard]] std::vector<ChartLegendItem> legend_items(const ChartSpec& spec,
                                                        const ChartLegendState& state);

// The spec to draw: hidden series removed and colours pinned to the original series index. While a
// series is highlighted the others get their alpha scaled by `dim` (0..1). Returns `spec`
// unchanged in content when nothing is hidden or highlighted. `kept`, when non-null, receives the
// original index of each remaining series.
[[nodiscard]] ChartSpec apply_legend(const ChartSpec& spec, const ChartLegendState& state,
                                     float dim = 0.35f, std::vector<std::size_t>* kept = nullptr);

} // namespace tessera::ui::chart

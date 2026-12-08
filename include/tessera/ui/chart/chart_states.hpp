// SPDX-License-Identifier: MIT
//
// Hover and selection states of an options chart (options.states, docs/design/chart-states.md):
// what the item under the pointer (hover) and the selected items (active) look like, and how the
// other items recede. A pure unit: colour filters and opacity factors, no scene and no clock.
//
// The hover emphasis itself is the ChartTween emphasis (0..1, ease-in and out over
// animations.hover_ms, instant with reduced motion); this unit turns that number into a colour
// tint and a dim factor, so a hovered bar lightens or darkens as it grows, and every other bar
// fades by the same eased amount. Selection (active) is a held state: no tween, the filter and
// the dim apply at once.
//
// Defaults keep the look of a chart that does not set options.states: no filter, no dim, so the
// hover emphasis is the size growth only (the pie dims others on its own, chart_pie.hpp).

#pragma once

#include "tessera/rendering/path/path_model.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace tessera::ui::chart {

// ApexCharts states.<hover|active>.filter.type.
enum class ChartStateFilter : std::uint8_t { None, Lighten, Darken };

// One state. `value` is the filter strength, 0..1: Lighten mixes the colour that fraction of the
// way to white, Darken to black (alpha is kept). `dim_others` is the opacity factor, 0..1, the
// items that are not in this state take while it holds; 1 leaves them alone.
struct ChartStateStyle {
    ChartStateFilter filter = ChartStateFilter::None;
    float value = 0.15f;
    float dim_others = 1.0f;
};

struct ChartStatesOptions {
    ChartStateStyle hover;  // the item under the pointer, scaled by its emphasis tween
    ChartStateStyle active; // the selected items
    // plotOptions allowMultipleDataPointsSelection: a click adds to the selection instead of
    // replacing it.
    bool allow_multiple_selection = false;
};

// The tint a state asks for at `strength` (0..1): positive lightens, negative darkens, 0 is none.
// Strength 0, a None filter and a non-finite value all give 0.
[[nodiscard]] float chart_state_tint(const ChartStateStyle& style, float strength) noexcept;

// `color` lightened (tint > 0) or darkened (tint < 0) by |tint| of the way to white or black.
// Rounds to nearest; alpha is untouched; tint 0 returns the colour unchanged.
[[nodiscard]] rendering::path::Rgba8 chart_apply_tint(rendering::path::Rgba8 color,
                                                      float tint) noexcept;

// The opacity factor of an item that is not in the state while it holds at `strength`: 1 at
// strength 0, `dim_others` at strength 1, linear between. Out-of-range inputs clamp.
[[nodiscard]] float chart_state_dim(const ChartStateStyle& style, float strength) noexcept;

// The selected keys of an options chart (ChartTween keys, options_chart_key), sorted and unique.
// toggle() follows allow_multiple: a click on an unselected key selects it (replacing the others
// unless multiple), a click on a selected key clears it. Returns true when the set changed.
class ChartSelection {
public:
    bool toggle(std::size_t key, bool allow_multiple);
    bool set(std::vector<std::size_t> keys);
    bool clear();
    [[nodiscard]] bool contains(std::size_t key) const noexcept;
    [[nodiscard]] bool empty() const noexcept {
        return keys_.empty();
    }
    [[nodiscard]] std::span<const std::size_t> keys() const noexcept {
        return keys_;
    }

private:
    std::vector<std::size_t> keys_;
};

} // namespace tessera::ui::chart

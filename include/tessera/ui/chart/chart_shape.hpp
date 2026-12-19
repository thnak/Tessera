// SPDX-License-Identifier: MIT
//
// Bar corner and marker shapes of the options-object chart API (docs/design/chart-options-api.md):
// rounded rectangles for bars (borderRadius, with the end or around application and the stacked
// rule) and the marker glyphs (circle, square, diamond, triangle, cross) as path shapes. Pure
// geometry, plot pixels, y down.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/rhi/geometry.hpp"

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace tessera::ui::chart {

namespace path = tessera::rendering::path;

enum class ChartMarkerShape : std::uint8_t { Circle, Square, Diamond, Triangle, Cross };

[[nodiscard]] std::string_view chart_marker_name(ChartMarkerShape shape) noexcept;
[[nodiscard]] std::optional<ChartMarkerShape>
chart_marker_from_name(std::string_view name) noexcept;

// A marker of half-extent `size` (its circumscribed radius: a circle of radius size, a square of
// half-side size, a diamond and a triangle with vertices size from the centre, a plus sign that
// spans +-size) as a closed sub-path appended to `out`. A non-positive or non-finite size adds
// nothing. The circle is the same four-arc outline the scatter chart has always drawn.
void append_marker(path::Path& out, ChartMarkerShape shape, path::PointF center, float size);

// Where a bar is rounded. End rounds the two corners at the value end of the bar, Around all four.
enum class ChartBarRadiusApplication : std::uint8_t { End, Around };
// In a stacked bar: Last rounds only the outermost segment of each stack side, All every segment.
enum class ChartBarRadiusStacked : std::uint8_t { Last, All };

struct ChartCornerRadii {
    float top_left = 0.0f;
    float top_right = 0.0f;
    float bottom_right = 0.0f;
    float bottom_left = 0.0f;

    [[nodiscard]] bool any() const noexcept {
        return top_left > 0.0f || top_right > 0.0f || bottom_right > 0.0f || bottom_left > 0.0f;
    }
};

// The corner radii of one bar. `positive_end` is true when the bar's value end is up (vertical) or
// right (horizontal), i.e. the value is not negative. `rounded` false (a stacked segment that is
// not the last) gives no radius. The radius is clamped by clamp_corner_radii.
[[nodiscard]] ChartCornerRadii bar_corner_radii(const rendering::rhi::Rect& rect, bool horizontal,
                                                bool positive_end, float radius,
                                                ChartBarRadiusApplication application,
                                                bool rounded) noexcept;

// CSS border-radius scaling: when two radii on one side exceed the side, all radii shrink by the
// same factor, so neighbouring corners never overlap.
[[nodiscard]] ChartCornerRadii clamp_corner_radii(const rendering::rhi::Rect& rect,
                                                  ChartCornerRadii radii) noexcept;

// The rectangle as one closed sub-path. Zero radii give exactly the four-line rectangle outline;
// a radius adds a cubic quarter arc per rounded corner.
void append_rounded_rect(path::Path& out, const rendering::rhi::Rect& rect, ChartCornerRadii radii);

// The same outline as a polygon (clockwise on screen from the top-left), each rounded corner cut
// into `steps` chords. For clipping (gradient bands, hatch).
[[nodiscard]] std::vector<path::PointF> rounded_rect_polygon(const rendering::rhi::Rect& rect,
                                                             ChartCornerRadii radii, int steps = 6);

} // namespace tessera::ui::chart

// SPDX-License-Identifier: MIT
//
// The polar chart group (docs/design/chart-polar.md): radialBar, gauge, polarArea, radar, funnel
// and pyramid as pure layout. Values and a plot rectangle in, marks out: no rasterizer, no clock,
// no text engine. The drawn marks (chart_polar_draw.hpp), the hit model, the tween records and the
// labels all derive from this one layout, so what is drawn, hovered and announced agree by
// construction.
//
// One mark is one data item, in the same order as the spec's data:
//   radialBar  one Ring per value of series[0] (outermost ring first), an arc on a faint track
//   gauge      one Arc for series[0].data[0], with optional threshold zones on the track
//   polarArea  one Wedge per value of series[0]: equal angles, the radius follows the value
//   radar      one Vertex per (series, spoke): marks[series * spokes + spoke]
//   funnel     one Segment per value of series[0], widths follow the values
//   pyramid    one Segment per value of series[0], heights follow the values
// Hidden items (legend toggles) keep their mark with zero extent, so a toggle tweens by identity.
//
// Angles are radians in screen space (y down): a point is centre + r * (cos a, sin a), an
// increasing angle turns clockwise, and 12 o'clock is -pi / 2 (chart_pie.hpp's convention).

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/chart_tooltip_types.hpp"
#include "tessera/ui/chart/chart_tween.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace tessera::ui::chart {

inline constexpr float kPolarPi = 3.14159265358979323846f;
inline constexpr float kPolarTwoPi = 6.28318530717958647692f;
// Items beyond this many (rings, wedges, segments, spokes) are not drawn; validation warns.
inline constexpr std::size_t kMaxPolarItems = 64;

[[nodiscard]] bool is_polar_type(ChartType type) noexcept;
// True when the polar type draws `fill` (every type draws Solid and Gradient; a pattern needs a
// convex shape, so radar polygons are drawn solid instead).
[[nodiscard]] bool polar_draws_fill(ChartType type, ChartFillType fill) noexcept;
// radialBar, polarArea, funnel and pyramid colour each point of series[0]; gauge and radar colour
// by series.
[[nodiscard]] bool polar_colors_by_point(ChartType type) noexcept;
// The number of legend entries and hide switches: points of series[0] for the point-coloured
// types, the series count for radar, 1 for gauge.
[[nodiscard]] std::size_t polar_item_count(const ChartSpec& spec) noexcept;

enum class PolarMarkKind : std::uint8_t { Ring, Arc, Wedge, Vertex, Segment };

struct PolarMark {
    PolarMarkKind kind = PolarMarkKind::Ring;
    std::size_t series = 0;
    std::size_t index = 0; // point (ring, wedge, segment), spoke (vertex), 0 (gauge)
    bool hidden = false;
    // Ring, Arc, Wedge: the drawn sweep [a0, a1] between r_in and r_out. Vertex: both angles are
    // the spoke's and r_out is the distance from the centre.
    float a0 = 0.0f;
    float a1 = 0.0f;
    float r_in = 0.0f;
    float r_out = 0.0f;
    // Segment: a trapezoid. rect is the top edge and the height (rect.width is the top width) and
    // bottom_half is half the bottom width; the shape is centred on the rect's centre line.
    rendering::rhi::Rect rect;
    float bottom_half = 0.0f;
    double value = 0.0;
    float fraction = 0.0f;  // value as a share of the domain (ring, arc, wedge, vertex) or of the
                            // largest value (segment)
    bool has_color = false; // a gauge threshold colour overrides the series colour
    rendering::path::Rgba8 color;
    rendering::path::PointF anchor; // tooltip and label anchor, raster pixels, final geometry
    // Written by apply_polar_records; 1 and 0 in a static layout.
    float opacity = 1.0f;
    float emphasis = 0.0f;
};

// A faint arc behind the marks: a ring track, or a gauge zone (with its colour).
struct PolarTrack {
    ChartSector sector;
    bool zone = false;
    rendering::path::Rgba8 color;
};

struct PolarLayoutParams {
    rendering::rhi::Rect plot;    // raster pixels the chart may use
    float pad_x = 0.0f;           // radar: room outside the outer ring for the spoke labels
    float pad_y = 0.0f;           // radar and gauge: the same, top and bottom
    std::span<const bool> hidden; // per item (polar_item_count); a missing entry is shown
    float scale = 1.0f;           // device scale of the pixel constants
};

struct PolarLayout {
    ChartType type = ChartType::RadialBar;
    rendering::rhi::Rect plot;
    rendering::path::PointF center;
    float outer_radius = 0.0f;
    float inner_radius = 0.0f; // radialBar hole, gauge arc inner edge
    float start_angle = 0.0f;  // radialBar, gauge: the dial; polarArea, radar: first spoke
    float end_angle = 0.0f;
    double domain_min = 0.0;
    double domain_max = 1.0;
    std::vector<PolarMark> marks;
    std::vector<PolarTrack> tracks;
    std::vector<float> grid_radii;   // radar and polarArea rings
    std::vector<double> grid_values; // the value of each ring
    std::vector<float> spoke_angles; // radar
    std::size_t spokes = 0;          // radar
    std::size_t series_count = 0;    // radar
    std::size_t visible_items = 0;
};

// An empty layout (no marks) for a spec of a non-polar type or a plot with no extent.
[[nodiscard]] PolarLayout layout_polar(const ChartSpec& spec, const PolarLayoutParams& params);

// Tween records of the marks (key = options_chart_key(series, index)) and the baseline the first
// draw grows from; apply_polar_records writes a tween's output back over a copy of the layout's
// marks (angles, radius, rect, opacity, emphasis), matched by key.
[[nodiscard]] std::vector<ChartTweenRecord> polar_records(const PolarLayout& layout);
[[nodiscard]] ChartTweenBaseline polar_baseline(const PolarLayout& layout);
void apply_polar_records(const PolarLayout& layout, std::span<const ChartTweenRecord> records,
                         std::vector<PolarMark>& out);

// The mark under `point` of `marks` (the layout's marks or an animated copy), or nothing. A ring
// or gauge arc is hit on its whole track, a wedge on its sector, a segment inside its trapezoid, a
// radar vertex within `radar_reach` pixels (the nearest wins).
[[nodiscard]] std::optional<std::size_t> polar_hit(const PolarLayout& layout,
                                                   std::span<const PolarMark> marks,
                                                   rendering::path::PointF point,
                                                   float radar_reach = 12.0f) noexcept;

// The pixel bounds of a mark (empty for a hidden or zero-extent one).
[[nodiscard]] rendering::rhi::Rect polar_mark_bounds(const PolarLayout& layout,
                                                     const PolarMark& mark) noexcept;

// Names. The category or point name: xaxis.categories[i] when present, else "Item N" (radar spokes:
// the category, else "Axis N"); the series name: "Series N" when unnamed.
[[nodiscard]] std::string polar_item_name(const ChartSpec& spec, std::size_t index);
[[nodiscard]] std::string polar_series_name(const ChartSpec& spec, std::size_t series);
// "Revenue: 42 (31%)" for the point-coloured types, "Sales, Speed: 7" for radar, "Speed: 72" for a
// gauge; empty for a mark that does not exist.
[[nodiscard]] std::string polar_mark_label(const ChartSpec& spec, const PolarLayout& layout,
                                           std::size_t mark);
// The tooltip record of one mark (chart_tooltip_types.hpp, drawn by the overlay of
// chart_overlay.hpp): the item name as the title and one entry with the value; a radar lists every
// shown series at the spoke. The anchor is the mark's anchor. Not visible for a mark that does not
// exist.
[[nodiscard]] ChartTooltip polar_tooltip(const ChartSpec& spec, const PolarLayout& layout,
                                         std::size_t mark, const OptionsChartPalette& palette);

// Role-neutral text alternative: the type, then every item with its value ("radial bar chart: A 70,
// B 55"); at most 200 values are listed, then "and N more". Empty for a non-polar type.
[[nodiscard]] std::string describe_polar_chart(const ChartSpec& spec);

// The data table fallback: header row, then one row per item (or per spoke for radar, one column
// per series). Values use the data label format when set.
struct PolarDataTable {
    std::vector<std::string> header;
    std::vector<std::vector<std::string>> rows;
};
[[nodiscard]] PolarDataTable polar_data_table(const ChartSpec& spec);

// Diagnostics of the polar options and series for `spec` (also run by validate_chart_options).
// Codes:
//   TESSERA_CHART_POLAR_ANGLE     start_angle or end_angle not finite, outside -360..360, or the
//                                 sweep not in (0, 360]
//   TESSERA_CHART_POLAR_RATIO     hollow_ratio outside 0..0.9, ring_gap outside 0..0.9,
//                                 gauge_thickness outside 0.02..0.6, neck_ratio outside 0..1
//   TESSERA_CHART_POLAR_DOMAIN    min and max not finite or min not below max, or a threshold
//                                 that is not finite or not ascending
//   TESSERA_CHART_POLAR_SPOKES    a radar with fewer than 3 spokes
//   TESSERA_CHART_POLAR_ITEMS     more than kMaxPolarItems items; the rest are not drawn (warning)
//   TESSERA_CHART_POLAR_NEGATIVE  a negative value in a polarArea, funnel or pyramid counts as 0
//                                 (warning)
//   TESSERA_CHART_POLAR_IGNORED   a polar option the type does not read, extra series ignored by a
//                                 single-series type, or a fill the type cannot draw (warnings)
//   TESSERA_CHART_POLAR_RINGS     rings outside 1..12, segment_gap outside 0..64
void validate_polar_options(const ChartSpec& spec, std::vector<ChartDiagnostic>& out);

} // namespace tessera::ui::chart

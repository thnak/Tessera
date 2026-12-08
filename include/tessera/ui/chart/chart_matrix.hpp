// SPDX-License-Identifier: MIT
//
// The matrix chart group as one record and one scene (docs/design/chart-matrix-types.md): heatmap,
// treemap, box plot, range bar, range area and timeline. `MatrixSpec` is the plain-data form of the
// options object for these types; build_matrix_scene turns it into a MatrixScene of items (the
// shapes with their stable tween keys, their hover family, their text and their keyboard
// neighbours), grid and axis guides, text labels and the legend, with no rasterizer. The layout
// units (chart_heatmap.hpp, chart_treemap.hpp, chart_boxplot.hpp, chart_range_bar.hpp,
// chart_range_area.hpp) own the geometry, so the drawn marks, the hit test, the tooltip and the
// keyboard model agree by construction.
//
// Text: the path seam has no text, so labels are glyph runs (chart_text.hpp). A scene built without
// a text backend carries no labels and reserves no margins for them; the per-point text of
// describe_matrix and matrix_data_table is there for the accessibility tree either way.
// Direction: options.rtl mirrors the whole picture about the vertical axis and moves the left axis
// to the right.

#pragma once

#include "tessera/ui/chart/chart_boxplot.hpp"
#include "tessera/ui/chart/chart_heatmap.hpp"
#include "tessera/ui/chart/chart_matrix_common.hpp"
#include "tessera/ui/chart/chart_range_area.hpp"
#include "tessera/ui/chart/chart_range_bar.hpp"
#include "tessera/ui/chart/chart_text_layout.hpp"
#include "tessera/ui/chart/chart_treemap.hpp"
#include "tessera/ui/chart/chart_tween.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::chart {

enum class MatrixKind : std::uint8_t { Heatmap, Treemap, BoxPlot, RangeBar, RangeArea, Timeline };

[[nodiscard]] std::string_view matrix_kind_name(MatrixKind kind) noexcept;
[[nodiscard]] std::optional<MatrixKind> matrix_kind_from_name(std::string_view name) noexcept;

struct MatrixOptions {
    bool dark = false; // theme mode: palette, grid and text colours
    bool rtl = false;  // right-to-left: mirrored geometry, the left axis on the right
    std::string title;
    bool tooltip = true;
    bool data_labels = true; // text inside cells, tiles and bars when it fits
    ChartNumberFormat value_format;
    std::vector<rendering::path::Rgba8> colors; // series colours; empty uses the theme palette
    ChartAnimationOptions animations = chart_animations_off();

    // heatmap
    HeatmapScale heat_scale;
    float cell_gap = 2.0f;
    // treemap
    float tile_gap = 2.0f;
    float tile_padding = 3.0f;
    float tile_header = 16.0f;
    int tree_depth = 6;
    // box plot (default vertical); range bar and timeline (default horizontal)
    std::optional<bool> horizontal;
    double whisker_k = 1.5;
    float box_width = 0.5f;
    // range bar and timeline
    RangeBarMode range_mode = RangeBarMode::Grouped;
    float bar_size = 0.7f;
    RangeAxis axis;
    // range area
    ChartCurve curve = ChartCurve::Straight;
    bool midline = true;
    // value axis bounds (box plot, range area)
    std::optional<double> min;
    std::optional<double> max;
    int tick_amount = 6;
    bool legend = true;
};

struct MatrixSpec {
    MatrixKind kind = MatrixKind::Heatmap;
    HeatmapData heatmap;
    TreemapNode treemap;
    TreemapDrill drill;
    std::vector<BoxPlotGroup> boxes;
    RangeBarData bars; // range bar and timeline
    RangeAreaData area;
    MatrixOptions options;
};

enum class MatrixShape : std::uint8_t { Rect, Circle, BandPoint };
// How a hovered item stands out: Grow (it grows by a pixel or two on every side), Outline (a
// contrast edge, for cells and tiles that must not cover their neighbours), Lift (a brighter fill).
enum class MatrixHover : std::uint8_t { Grow, Outline, Lift };

// Where an item's text goes: centred inside, left-aligned in the top band (a treemap group header),
// outside to the right of the rectangle, or centred above it.
enum class MatrixLabelAt : std::uint8_t { Center, Top, Right, Above };

struct MatrixItem {
    std::size_t key = 0; // stable across updates: the tween matches by it
    MatrixShape shape = MatrixShape::Rect;
    rendering::rhi::Rect
        rect; // Rect and Circle (bounding box); a BandPoint's x, y_high, 0, y_low - y_high
    rendering::path::Rgba8 fill;
    rendering::path::Rgba8 stroke{0, 0, 0, 0};
    float stroke_width = 0.0f;
    float radius = 0.0f; // corner radius
    float opacity = 1.0f;
    std::size_t group = 0;             // the hover family: items of one group stand out together
    std::size_t primary = kMatrixNone; // the item (index) that carries the hover of its group
    bool hit = false;                  // a target of the pointer and the keyboard
    MatrixHover hover = MatrixHover::Grow;
    std::string label; // text drawn inside when it fits
    MatrixLabelAt label_at = MatrixLabelAt::Center;
    std::string title;      // "Mon, 9am", "Alpha", "Q3"
    std::string value_text; // "12", "10 - 20", "median 4.5"
    std::size_t series = 0;
    std::size_t index = 0; // the index within its series or grid
    // Keyboard neighbours (indices in MatrixScene::items): left, right, up, down.
    std::array<std::size_t, 4> nav{kMatrixNone, kMatrixNone, kMatrixNone, kMatrixNone};
};

struct MatrixGuide {
    rendering::path::PointF a;
    rendering::path::PointF b;
    bool axis = false; // an axis line (stronger) rather than a grid line
};

struct MatrixLegendEntry {
    rendering::rhi::Rect swatch;
    rendering::path::Rgba8 color;
    std::string text;                // empty for a bare swatch of a gradient bar
    rendering::path::PointF text_at; // left edge and baseline
    bool text_end = false;           // anchor End (right-to-left, or the right end of a bar)
};

struct MatrixScene {
    MatrixKind kind = MatrixKind::Heatmap;
    rendering::rhi::Rect plot;
    std::vector<MatrixItem> items;
    std::vector<MatrixGuide> guides;
    std::vector<ChartTextRun> labels; // axis ticks, titles, legend text: static
    std::vector<MatrixLegendEntry> legend;
    std::vector<MatrixDiagnostic> diagnostics;
    std::vector<std::size_t> series_first; // BandPoint items: first item of each series
    std::size_t series_count = 0;
    bool rtl = false;
    // Which RangeArea options reached the draw: the curve and the midline.
    ChartCurve curve = ChartCurve::Straight;
    bool midline = false;
    // Breadcrumb of a drilled treemap ("Root > Group"), empty at the top.
    std::string breadcrumb;
    // The treemap layout the scene came from (ids, depth, share), for the host's drill logic.
    TreemapLayout treemap;
};

// The series colours of a theme (or options.colors when set), and the theme colours.
[[nodiscard]] std::vector<rendering::path::Rgba8> matrix_palette(const MatrixOptions& options);
[[nodiscard]] rendering::path::Rgba8 matrix_background(bool dark) noexcept;
[[nodiscard]] rendering::path::Rgba8 matrix_grid_color(bool dark) noexcept;
[[nodiscard]] rendering::path::Rgba8 matrix_axis_color(bool dark) noexcept;

// Diagnostics of the spec without building the scene.
[[nodiscard]] std::vector<MatrixDiagnostic> validate_matrix_spec(const MatrixSpec& spec);

// Builds the scene for a raster of width x height pixels. With a text backend in `text` the scene
// has labels, a legend and the margins for them; without one it has the marks only.
[[nodiscard]] MatrixScene build_matrix_scene(const MatrixSpec& spec, std::uint32_t width,
                                             std::uint32_t height,
                                             const ChartTextContext& text = {});

// The item under a point (raster pixels), or kMatrixNone: the topmost item with hit set (a circle
// by distance, a band by its polygon, a rect by containment).
[[nodiscard]] std::size_t matrix_hit_test(const MatrixScene& scene, rendering::path::PointF point);

// Role-neutral text alternative: the kind, then every point with its value ("Mon, 9am: 12"); at
// most 200 points are listed, then "and N more".
[[nodiscard]] std::string describe_matrix(const MatrixSpec& spec);

// The data as a table for the accessibility tree and for a visible fallback: a header row and one
// row per record, cells as text. At most kMaxMatrixTableRows rows; `truncated` says when more
// existed.
struct MatrixDataTable {
    std::vector<std::string> header;
    std::vector<std::vector<std::string>> rows;
    bool truncated = false;
};
inline constexpr std::size_t kMaxMatrixTableRows = 500;
[[nodiscard]] MatrixDataTable matrix_data_table(const MatrixSpec& spec);

// The tooltip lines of an item: its title, then its value text. Empty for kMatrixNone.
[[nodiscard]] std::vector<std::string> matrix_tooltip_lines(const MatrixScene& scene,
                                                            std::size_t item);

// "Mon, 9am: 12" for the live region; empty for kMatrixNone.
[[nodiscard]] std::string matrix_item_text(const MatrixScene& scene, std::size_t item);

} // namespace tessera::ui::chart

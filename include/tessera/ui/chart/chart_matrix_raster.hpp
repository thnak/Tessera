// SPDX-License-Identifier: MIT
//
// Raster of the matrix chart group (docs/design/chart-matrix-types.md): heatmap, treemap, box plot,
// range bar, range area and timeline drawn from a MatrixSpec into a retained RGBA8 image through
// the path seam, with the tween, hover, keyboard focus, tooltip and text of the options chart.
//
//  - Animation: the first update() reveals the chart (heatmap cells, tiles, box glyphs and bands
//  pop
//    in from their centres with a fade; range bars grow from the axis with the `gradually` stagger,
//    mirrored in RTL), set_spec() tweens old items to new by stable key (a drilled treemap zooms:
//    tiles that stay move, new ones grow in, old ones fade out), hover emphasises the hovered glyph
//    and dims the rest. Reduced motion (the record or set_reduced_motion) shows the end state at
//    once; an idle chart does nothing in advance() and update(), so it schedules no wake.
//  - The drawn image comes from the tweened records while a tween runs and from the same records
//    once it ends, so the last frame is bit-identical to a never-animated chart.
//  - Redraws reuse their buffers: the shape pool, the draw list and the polygon scratch are members
//    that keep their capacity, so a redraw of a static scene adds no shape allocation. Text
//    compositing (glyph bitmaps), the tooltip and a curved range area's flattening still allocate,
//    as the other chart rasters do; advance() and an idle update() allocate nothing.
//  - Text (labels, axes, legend, tooltip) is drawn only with a text backend in the config; item
//    labels appear once the reveal ends.

#pragma once

#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/chart_keynav.hpp"
#include "tessera/ui/chart/chart_matrix.hpp"
#include "tessera/ui/chart/chart_raster.hpp"
#include "tessera/ui/chart/chart_tween.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace tessera::ui::chart {

struct MatrixConfig {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    MatrixSpec spec;
    path::Rgba8 background{0, 0, 0, 0};
    ChartTextContext text; // backend null draws no text; the backend must outlive the raster
};

class MatrixChartRaster final {
public:
    // Throws std::invalid_argument for a zero or oversized raster (kMaxChartRaster*).
    MatrixChartRaster(path::PathRasterizer& rasterizer, const MatrixConfig& config);

    // Replaces the spec (same size). Bad data never fails: it becomes diagnostics (diagnostics()
    // after the next update()) and gaps.
    void set_spec(const MatrixSpec& spec);

    [[nodiscard]] ChartRasterUpdate update();
    void invalidate() noexcept {
        invalid_ = true;
    }

    bool advance(double dt_ms);
    [[nodiscard]] bool animating() const noexcept {
        return tween_.is_active();
    }
    void set_reduced_motion(bool reduced);
    [[nodiscard]] const ChartTween& tween() const noexcept {
        return tween_;
    }

    // Hover (raster pixels): the item under the point stands out with its group, the rest dim, a
    // tooltip shows. True when the hovered item changed. Needs one update() first.
    bool set_hover_point(path::PointF point);
    bool clear_hover();
    [[nodiscard]] std::size_t hovered() const noexcept {
        return hover_;
    }

    // Keyboard (the roving focus of the scene's neighbour links). Enter on a treemap group drills
    // in.
    ChartKeyNavResult key(ChartKey key);
    bool set_focus(std::size_t item);
    [[nodiscard]] std::size_t focused() const noexcept {
        return focus_;
    }
    // The live-region text of the focus ("Mon, 9am: 12"); empty with no focus.
    [[nodiscard]] std::string live_text() const;

    // Treemap drill-down; both rebuild the scene on the next update().
    bool drill_into(std::size_t node_id);
    bool drill_up();

    [[nodiscard]] const MatrixSpec& spec() const noexcept {
        return config_.spec;
    }
    [[nodiscard]] const MatrixScene& scene() const noexcept {
        return scene_;
    }
    [[nodiscard]] std::string describe() const {
        return describe_matrix(config_.spec);
    }
    [[nodiscard]] MatrixDataTable data_table() const {
        return matrix_data_table(config_.spec);
    }
    [[nodiscard]] std::span<const std::uint8_t> pixels() const noexcept {
        return pixels_;
    }
    [[nodiscard]] std::uint32_t width() const noexcept {
        return config_.width;
    }
    [[nodiscard]] std::uint32_t height() const noexcept {
        return config_.height;
    }

private:
    struct DrawItem {
        const MatrixItem* item = nullptr;
        ChartTweenRecord rec;
    };

    void rebuild();
    void start_tween(bool first);
    [[nodiscard]] ChartAnimationOptions effective_options() const;
    void rebuild_text();
    void draw();
    path::PathShape& acquire();
    void draw_item(const DrawItem& d, float emphasis, bool dimmed);
    void draw_bands(float emphasis);
    void draw_tooltip();
    void collect_records(std::vector<ChartTweenRecord>& out) const;
    [[nodiscard]] const MatrixItem* find_item(std::size_t key) const;

    path::PathRasterizer* rasterizer_;
    MatrixConfig config_;
    MatrixScene scene_;
    std::vector<MatrixItem> ghosts_; // items of the previous scene still leaving
    std::vector<std::pair<std::size_t, std::size_t>> key_index_; // key -> scene item, sorted
    std::vector<std::uint8_t> pixels_;
    ChartTween tween_;
    std::vector<ChartTweenRecord> records_; // scratch
    std::vector<DrawItem> draw_list_;       // scratch
    std::vector<path::PathShape> pool_;     // scratch shapes, capacity kept
    std::size_t pool_used_ = 0;
    std::vector<path::PointF> poly_; // scratch polygon
    std::vector<ChartTextRun> runs_; // static runs, then item labels
    std::size_t static_runs_ = 0;
    double motion_left_ms_ = 0.0; // reveal or update time left (hover not counted)
    std::size_t hover_ = kMatrixNone;
    std::size_t focus_ = kMatrixNone;
    std::size_t emph_key_ = 0; // tween key whose emphasis drives emph_group_
    std::size_t emph_group_ = kMatrixNone;
    float emph_value_ = 0.0f;                 // the emphasis of emph_key_ in the frame being drawn
    std::vector<RangeAreaPoint> band_points_; // scratch for curved bands
    bool rebuild_needed_ = true;
    bool scene_ready_ = false;
    bool invalid_ = true;
    bool host_reduced_motion_ = false;
};

} // namespace tessera::ui::chart

// SPDX-License-Identifier: MIT
//
// Raster of the map chart family (docs/design/chart-map-family.md section 9): choropleth, bubble
// and arc maps, as boundary maps or hex and pixel tile maps, drawn from a MapSpec into a retained
// RGBA8 image through the path seam, with the tween, hover, keyboard focus, tooltip, legend,
// camera, drilldown and states of the other chart rasters.
//
//  - Animation: the first update() reveals the map (regions and bubbles pop in from their centres
//    with a fade, arcs draw themselves along their length); set_spec() tweens bubble sizes and
//    blends fills, and a change of layout morphs each boundary into its cell; a drilldown zooms the
//    opened region to fill the plot while the child map grows out of it (and the reverse going up);
//    hover emphasises the region under the pointer; flow beads travel along the arcs (the one
//    perpetual animation, only with animations enabled) and the loading skeleton pulses. Reduced
//    motion (the spec or set_reduced_motion) shows the end state at once and parks the beads at
//    rest, so a map with no tween running schedules no wake.
//  - Camera: zoom_by and pan_by act on the drawn picture; hit testing and the tooltip follow it.
//  - Text (title, legend, breadcrumb, labels, tooltip) is drawn only with a text backend in config.

#pragma once

#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/chart_keynav.hpp"
#include "tessera/ui/chart/chart_map.hpp"
#include "tessera/ui/chart/chart_raster.hpp"
#include "tessera/ui/chart/chart_tween.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace tessera::ui::chart {

struct MapConfig {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    MapSpec spec;
    std::shared_ptr<const MapPack> pack; // null reads map_sample_pack()
    path::Rgba8 background{0, 0, 0, 0};
    ChartTextContext text; // backend null draws no text; the backend must outlive the raster
};

// What a click did.
struct MapClick {
    enum class Kind : std::uint8_t { None, Select, Deselect, Drill, Up, Crumb, Expand };
    Kind kind = Kind::None;
    std::string key; // region, place or crumb target; empty for None
};

class MapChartRaster final {
public:
    // Throws std::invalid_argument for a zero or oversized raster (kMaxChartRaster*).
    MapChartRaster(path::PathRasterizer& rasterizer, const MapConfig& config);

    // Replaces the spec (same size, same pack); the drilldown path is kept when its geometry still
    // exists. Bad data never fails: it is diagnostics() after the next update() and gaps.
    void set_spec(const MapSpec& spec);
    [[nodiscard]] ChartRasterUpdate update();
    void invalidate() noexcept {
        invalid_ = true;
    }
    bool advance(double dt_ms);
    [[nodiscard]] bool animating() const noexcept;
    void set_reduced_motion(bool reduced);

    // Pointer (raster pixels). Needs one update() first.
    bool set_hover_point(path::PointF point);
    bool clear_hover();
    [[nodiscard]] std::size_t hovered() const noexcept {
        return hover_;
    }
    MapClick click(path::PointF point);

    // Keyboard: arrows move between regions (bubbles, arcs), Enter drills into a region with a
    // child map, zooms into a cluster (MapClick::Kind::Expand) or toggles its selection, Escape
    // clears the focus and then goes up one level, Home returns to the root.
    ChartKeyNavResult key(ChartKey key);
    bool drill_key(MapDrillKey key);
    bool set_focus(std::size_t item);
    [[nodiscard]] std::size_t focused() const noexcept {
        return focus_;
    }
    [[nodiscard]] std::string live_text() const;

    // Drilldown by key and breadcrumb.
    bool drill_into(std::string_view region_key);
    bool drill_up();
    bool drill_to(std::size_t crumb);
    [[nodiscard]] const MapDrillState& drill() const noexcept {
        return drill_;
    }
    [[nodiscard]] const std::vector<std::string>& selection() const noexcept {
        return selected_;
    }

    // Camera: factor > 1 zooms in about `anchor` (raster pixels), pan moves the picture.
    bool zoom_by(path::PointF anchor, double factor);
    bool pan_by(float dx, float dy);
    void reset_view();
    [[nodiscard]] float zoom() const noexcept {
        return cam_zoom_;
    }

    [[nodiscard]] const MapSpec& spec() const noexcept {
        return config_.spec;
    }
    [[nodiscard]] const MapScene& scene() const noexcept {
        return scene_;
    }
    [[nodiscard]] std::string describe() const {
        return describe_map(config_.spec, *pack_);
    }
    [[nodiscard]] MapDataTable data_table() const {
        return map_data_table(config_.spec, *pack_);
    }
    // The tooltip lines of the hovered (else focused) item; empty with none or with tooltips off.
    [[nodiscard]] std::vector<std::string> tooltip_lines() const;
    [[nodiscard]] float morph() const noexcept {
        return morph_;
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
    struct Xf {
        float s = 1.0f;
        float tx = 0.0f;
        float ty = 0.0f;
        [[nodiscard]] path::PointF apply(path::PointF p) const noexcept {
            return {p.x * s + tx, p.y * s + ty};
        }
    };
    struct Transition {
        bool active = false;
        bool into = true;
        double elapsed_ms = 0.0;
        double duration_ms = 0.0;
        std::string region; // the opened (or left) region key
        MapScene old_scene;
    };

    void rebuild();
    void start_tween(bool first);
    [[nodiscard]] ChartAnimationOptions effective_options() const;
    [[nodiscard]] bool motion_allowed() const;
    void rebuild_text();
    void draw();
    void draw_layer(const MapScene& scene, const Xf& xf, float alpha, bool live);
    void draw_chrome();
    void draw_states();
    void draw_tooltip();
    void draw_region(const MapItem& it, const Xf& xf, float alpha, bool live, float emphasis,
                     const ChartTweenRecord* rec);
    void draw_arc(const MapItem& it, const Xf& xf, float alpha, float progress);
    path::PathShape& acquire();
    [[nodiscard]] Xf camera() const noexcept;
    [[nodiscard]] path::PointF to_scene(path::PointF raster) const noexcept;
    [[nodiscard]] path::PointF to_raster(path::PointF scene) const noexcept;
    [[nodiscard]] Xf layer_xf(bool old_layer) const noexcept;
    void begin_transition(bool into, std::string region);
    void set_camera_target(float zoom, float pan_x, float pan_y);
    void clamp_camera(float& zoom, float& pan_x, float& pan_y) const noexcept;

    path::PathRasterizer* rasterizer_;
    MapConfig config_;
    std::shared_ptr<const MapPack> pack_;
    MapDrillState drill_;
    MapScene scene_;
    std::vector<std::pair<std::size_t, std::size_t>> key_index_; // item key -> scene item, sorted
    std::vector<std::pair<std::size_t, path::Rgba8>> prev_fill_; // by item key, for the blend
    std::vector<std::uint8_t> pixels_;
    ChartTween tween_;
    std::vector<ChartTweenRecord> records_;
    std::vector<path::PathShape> pool_;
    std::size_t pool_used_ = 0;
    std::vector<ChartTextRun> runs_;
    std::vector<ChartTextRun> dynamic_runs_;
    std::vector<std::string> selected_;
    Transition trans_;
    std::string pending_region_;
    bool pending_into_ = true;
    bool pending_transition_ = false;
    std::size_t hover_ = kMatrixNone;
    std::size_t focus_ = kMatrixNone;
    float morph_ = 0.0f;
    float morph_target_ = 0.0f;
    float color_t_ = 1.0f;
    double motion_left_ms_ = 0.0;
    double flow_ms_ = 0.0;
    double loading_ms_ = 0.0;
    float cam_zoom_ = 1.0f;
    float cam_pan_x_ = 0.0f;
    float cam_pan_y_ = 0.0f;
    float cam_from_[3] = {1.0f, 0.0f, 0.0f};
    float cam_to_[3] = {1.0f, 0.0f, 0.0f};
    double cam_ms_ = 0.0;
    bool cam_active_ = false;
    bool rebuild_needed_ = true;
    bool scene_ready_ = false;
    bool invalid_ = true;
    bool host_reduced_motion_ = false;
};

} // namespace tessera::ui::chart

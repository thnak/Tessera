// SPDX-License-Identifier: MIT
//
// SankeyChartRaster: a Sankey diagram from a SankeySpec into a retained RGBA8 image, the unit
// ChartSurface::make_sankey hosts (docs/design/chart-companion-types.md section 5). It joins the
// pure pieces that already exist: the layout (chart_sankey.hpp), the scene, probe, hover model and
// SankeyRaster (chart_sankey_draw.hpp), the update and hover tween (chart_sankey_tween.hpp) and the
// node labels and hover readout (chart_sankey_text.hpp).
//
// Contract, like the polar and map rasters: the image is a function of the spec, the hover and the
// tween; update() redraws only when one of them changed; a static chart schedules nothing. The
// layout fills the whole raster. Text (labels, tooltip) is drawn only with a text backend; the
// accessibility text (describe, data_table_text) never needs one.
//
// Bad data never throws: what the layout drops (unknown or duplicate ids, self links, bad values,
// cycle back edges) and option values out of range are Warning diagnostics.

#pragma once

#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/chart_raster.hpp"
#include "tessera/ui/chart/chart_sankey.hpp"
#include "tessera/ui/chart/chart_sankey_draw.hpp"
#include "tessera/ui/chart/chart_sankey_tween.hpp"
#include "tessera/ui/chart/chart_text_layout.hpp"
#include "tessera/ui/chart/chart_text_options.hpp"
#include "tessera/ui/chart/chart_tween.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::chart {

inline constexpr std::string_view kChartSankeyOption = "TESSERA_CHART_SANKEY_OPTION";

struct SankeyChartOptions {
    SankeyAlign align = SankeyAlign::Justify;
    float node_width = 16.0f;  // pixels at scale 1; must be > 0
    float node_padding = 8.0f; // vertical gap between nodes of a column; must be >= 0
    bool loop_back_edges = false;
    bool gradient = true;      // ribbon colour runs from the source to the target node
    float link_opacity = 0.5f; // 0..1
    float hover_dim = 0.25f;   // opacity of what the hover does not keep, 0..1
    bool labels = true;        // node labels beside the nodes
    bool show_values = false;  // the node value after its label
    bool tooltip = true;       // the hover readout
    bool dark = false;         // text and tooltip colours
    ChartNumberFormat value_format;
    // Update and hover tween. Off by default like every chart record (chart_animations_off): an
    // animating chart must be driven. Off, a change shows at once.
    ChartAnimationOptions animations = chart_animations_off();
};

struct SankeySpec {
    SankeyData data;
    SankeyChartOptions options;
};

struct SankeyChartConfig {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    SankeySpec spec;
    path::Rgba8 background{0, 0, 0, 0};
    // The text engine and device scale; backend null draws no text.
    ChartTextContext text;
};

// The layout's drops and the option values out of range, as Warning ChartDiagnostics (the layout
// codes, kChartSankeyOption for options). Never an Error: a Sankey always draws what is valid.
[[nodiscard]] std::vector<ChartDiagnostic> validate_sankey_spec(const SankeySpec& spec);

// "left", "right", "center", "justify"; nullopt for an unknown name.
[[nodiscard]] std::optional<SankeyAlign> sankey_align_from_name(std::string_view name) noexcept;

// The colour of node `index` that names none: `colors` cycled when not empty, otherwise the chart
// palette of the light or dark theme.
[[nodiscard]] path::Rgba8 sankey_node_palette_color(std::size_t index,
                                                    std::span<const path::Rgba8> colors, bool dark);

// One sentence for assistive technology: node and link counts, then every link as "source to
// target value" (capped at kMaxSankeyDescribedLinks, then "and N more").
inline constexpr std::size_t kMaxSankeyDescribedLinks = 64;
[[nodiscard]] std::string describe_sankey(const SankeyLayout& layout,
                                          const ChartNumberFormat& format = {});
// The data table fallback: "Source\tTarget\tValue", then one row per kept link.
[[nodiscard]] std::string sankey_data_table_text(const SankeyLayout& layout,
                                                 const ChartNumberFormat& format = {});

class SankeyChartRaster final {
public:
    // Throws std::invalid_argument for a zero or oversized raster (kMaxChartRaster*).
    SankeyChartRaster(path::PathRasterizer& rasterizer, const SankeyChartConfig& config);

    // Replaces the spec (same raster size); the layout change tweens by node id. Always accepted
    // (bad data is dropped, not refused); `diagnostics` receives validate_sankey_spec. The hover is
    // cleared.
    bool set_spec(const SankeySpec& spec, std::vector<ChartDiagnostic>* diagnostics = nullptr);

    [[nodiscard]] ChartRasterUpdate update();
    void invalidate() noexcept {
        dirty_ = true;
    }

    // Animation: advance() moves the tween (true when the frame changed); the host calls it per
    // frame while animating(), then update().
    bool advance(double dt_ms);
    [[nodiscard]] bool animating() const noexcept {
        return tween_.is_active();
    }
    void set_reduced_motion(bool reduced);

    // Hover (raster pixels): the node or link under `point` is kept, the rest dims by a tween, and
    // the tooltip follows the point. True when the hovered item changed (or the tooltip moved).
    bool set_hover_point(path::PointF point);
    bool clear_hover();
    [[nodiscard]] SankeyHit hovered() const noexcept {
        return hover_;
    }
    // The hover readout lines (empty without a hover or with tooltips off).
    [[nodiscard]] std::vector<std::string> tooltip_lines() const;

    [[nodiscard]] std::string describe() const {
        return describe_sankey(layout_, config_.spec.options.value_format);
    }
    [[nodiscard]] std::string data_table_text() const {
        return sankey_data_table_text(layout_, config_.spec.options.value_format);
    }

    [[nodiscard]] const SankeySpec& spec() const noexcept {
        return config_.spec;
    }
    [[nodiscard]] const SankeyLayout& layout() const noexcept {
        return layout_;
    }
    [[nodiscard]] const SankeyScene& scene() const noexcept {
        return scene_;
    }
    [[nodiscard]] std::span<const std::uint8_t> pixels() const noexcept {
        return raster_.pixels();
    }
    [[nodiscard]] std::uint32_t width() const noexcept {
        return raster_.width();
    }
    [[nodiscard]] std::uint32_t height() const noexcept {
        return raster_.height();
    }

private:
    void relayout();
    void retarget();
    void apply_motion();
    [[nodiscard]] float scale() const noexcept {
        return config_.text.scale > 0.0f ? config_.text.scale : 1.0f;
    }

    SankeyChartConfig config_;
    SankeyRaster raster_;
    SankeyLayout layout_;
    SankeyTween tween_;
    SankeyScene scene_;
    std::vector<ChartTextRun> runs_;
    std::vector<path::PathShape> tip_shapes_;
    SankeyHit hover_;
    path::PointF hover_point_{};
    bool host_reduced_motion_ = false;
    bool dirty_ = true;
};

} // namespace tessera::ui::chart

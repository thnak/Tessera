// SPDX-License-Identifier: MIT
//
// The interaction overlay of an options chart (docs/design/chart-interaction.md section 8): what
// the crosshair, hover markers, tooltip box, brush selection and zoom-reset button look like, as
// path shapes and text runs. A pure function of the overlay model (plain data the
// ChartInteraction controller produces), the drawn spec and its scene: no rasterizer, no clock, no
// allocation outside the returned vectors. OptionsChartRaster composites the result over the chart
// image after the marks and the text, so a hosted surface shows exactly these pixels.
//
// Everything is in raster pixels (the space of OptionsChartScene) and scales with the text
// context's device scale. The look follows options.theme.mode (light and dark). The overlay has no
// animation of its own: the legend toggle and the zoom tween run on the series and the viewport,
// which already honour reduced motion, and the crosshair and tooltip follow the pointer.
//
// Text is drawn only with a text backend: without one the tooltip and the reset button are
// omitted, while the crosshair, the markers and the brush selection still draw.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/chart/chart_overlay_model.hpp"
#include "tessera/ui/chart/chart_text_layout.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace tessera::ui::chart {

// The overlay of `model` over a raster of width x height. `spec` and `scene` belong together (the
// scene built from that spec). Empty for an empty model.
[[nodiscard]] ChartOverlayDraw build_chart_overlay(const ChartSpec& spec,
                                                   const OptionsChartScene& scene,
                                                   const ChartOverlayModel& model,
                                                   const ChartTextContext& text,
                                                   std::uint32_t width, std::uint32_t height);

// The reset-zoom button box in the top-right of the plot; zero size without a text backend (the
// button carries a label) or a plot. Independent of the model so the controller can hit-test it.
[[nodiscard]] rendering::rhi::Rect chart_reset_button_rect(const ChartSpec& spec,
                                                           const OptionsChartScene& scene,
                                                           const ChartTextContext& text);

// The legend entry under `pointer` (its index in options.legend.entries, else in the series), from
// the layout the scene drew.
[[nodiscard]] std::optional<std::size_t> chart_legend_hit(const OptionsChartScene& scene,
                                                          rendering::path::PointF pointer) noexcept;

// The label of the reset button.
inline constexpr const char* kChartResetLabel = "Reset zoom";

} // namespace tessera::ui::chart

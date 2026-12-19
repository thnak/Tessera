// SPDX-License-Identifier: MIT
//
// Chart text layout (docs/design/chart-text.md): a pure unit that turns the labels of a chart and
// the options' titles and legend into the plot rectangle the text leaves and a list of positioned
// runs. Values in, records out: it measures through a ChartTextBackend, draws nothing, reads no
// clock or locale, and gives the same answer for the same inputs on every host.
//
// Axes are positional: x is the bottom axis, y the left axis. Label positions are fractions of the
// plot, from the left (x) or from the top (y), so the layout does not depend on the plot it
// computes. Margins grow with the widest y label, the title block, the legend, the axis titles and
// the (possibly rotated) x labels; labels that would touch are skipped by a uniform stride, a label
// wider than its band is trimmed when asked to, and a run is kept inside the image.

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/chart_text.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tessera::ui::chart {

// The empty margin kept around everything, in pixels at scale 1.
inline constexpr float kChartTextInset = 8.0f;

// The text engine and the device scale. `scale` multiplies every font size, gap and inset (a chart
// raster at 2x device pixels passes 2, so the text keeps its logical size and is rasterized at
// device resolution). The backend is not owned and must outlive the chart.
struct ChartTextContext {
    const ChartTextBackend* backend = nullptr;
    float scale = 1.0f;
};

struct ChartTextPalette {
    rendering::path::Rgba8 text;  // titles, legend, data labels
    rendering::path::Rgba8 muted; // tick labels, axis titles, subtitle
    std::vector<rendering::path::Rgba8> series;
};

// The labels of one axis, before pixel positions.
struct ChartAxisLabels {
    std::vector<std::string> labels;
    std::vector<float> positions; // 0..1 along the plot from the axis start, one per label
    bool category = false;        // a category axis: each label owns an equal band
};

struct ChartTextAxes {
    ChartAxisLabels x; // bottom
    ChartAxisLabels y; // left
    // Extra margin, in raster pixels, for text that sits outside the plot: data labels above the
    // tallest bar or point, below a negative bar, or right of the longest horizontal bar.
    float top_reserve = 0.0f;
    float right_reserve = 0.0f;
    float bottom_reserve = 0.0f;
};

struct ChartLegendSwatch {
    rendering::rhi::Rect rect;
    rendering::path::Rgba8 color;
};

// The clickable box of a legend entry (swatch, gap and name) and the series it stands for: the
// index in options.legend.entries when set, otherwise in the spec's series.
struct ChartLegendHit {
    rendering::rhi::Rect rect;
    std::size_t series = 0;
};

struct ChartTextLayout {
    rendering::rhi::Rect plot;      // raster pixels, what is left for the marks
    std::vector<ChartTextRun> runs; // draw order: title, axis labels and titles, legend
    std::vector<ChartLegendSwatch> swatches;
    std::vector<ChartLegendHit> legend_hits;
    std::vector<rendering::rhi::Rect> strikes; // lines through the names of hidden series
    float x_rotation = 0.0f;                   // degrees applied to the bottom labels
    std::size_t x_labels_shown = 0;            // after trimming and skipping
    std::size_t y_labels_shown = 0;
};

// The layout for a raster of width x height. An empty layout (plot of zero size) when the context
// has no backend or the raster is too small to hold any text.
[[nodiscard]] ChartTextLayout layout_chart_text(const ChartSpec& spec, const ChartTextAxes& axes,
                                                const ChartTextContext& context,
                                                const ChartTextPalette& palette,
                                                std::uint32_t width, std::uint32_t height);

[[nodiscard]] ChartTextRun chart_text_run(std::string text, float px, float x, float baseline,
                                          ChartTextAnchor anchor, rendering::path::Rgba8 color,
                                          float rotation = 0.0f);
// Shifts a run of rotation 0 horizontally so no part of it leaves [margin, width - margin]; a run
// wider than that keeps its left edge at the margin.
void chart_text_clamp_x(const ChartTextBackend& backend, ChartTextRun& run, float width,
                        float margin);

} // namespace tessera::ui::chart

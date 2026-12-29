// SPDX-License-Identifier: MIT
//
// The developer C++ of the pages with chart surfaces (issue #1076): the surface boxes of
// `ChartsPage` (LineChart, AreaChart, Sparkline, PieChart, DonutChart) and `MarksPage`
// (SankeyChart) are empty TSX boxes; `chart_surfaces<Page>` makes the real `ChartSurface` rasters
// the spec says fill them, and `ChartsHost` attaches each by id and ticks the `ChartSurfaceHost`
// once so the first frame draws the data. It holds no device of its own: the surfaces borrow the
// capture rig's (or the window group's) device and the one ThorVG rasterizer the driver lends, both
// of which outlive it.

#pragma once

#include "ChartsPage.hpp"
#include "MarksPage.hpp"
#include "tessera/app/host.hpp"
#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/ui/chart/chart_series.hpp"
#include "tessera/ui/chart/chart_surface.hpp"
#include "tessera/ui/chart/chart_surface_host.hpp"
#include "tessera/ui/chart/line_chart.hpp"
#include "tessera/ui/chart/pie_chart.hpp"
#include "tessera/ui/chart/sankey_chart.hpp"
#include "tessera/ui/chart/sparkline.hpp"
#include "tessera/ui/frame/tick_host.hpp"
#include "tessera/ui/scene/node.hpp"

#include <array>
#include <charconv>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace gallery {

// The demo data, shared by the line, area and sparkline series so the three boxes read as the
// same trend at three scales (values are the 0..100 axis range of the page).
inline constexpr std::array<float, 9> kTrendValues{12.0F, 28.0F, 22.0F, 41.0F, 55.0F,
                                                   47.0F, 63.0F, 78.0F, 69.0F};

// A surface and the id of the box it fills.
struct HostedSurface {
    std::string id;
    std::unique_ptr<tessera::ui::chart::ChartSurface> surface;
};

// The role colours a surface paints with. A surface is a raster, so no sheet rule reaches it: the
// host reads the active theme's tokens, as an app filling these boxes has to. The defaults are the
// light theme's values, for a host that has no theme.
struct ChartColors {
    tessera::rendering::path::Rgba8 accent{11, 92, 173, 255};
    tessera::rendering::path::Rgba8 success{26, 107, 58, 255};
    tessera::rendering::path::Rgba8 warning{138, 90, 0, 255};
    tessera::rendering::path::Rgba8 danger{179, 38, 30, 255};
};

// A theme token written as `#rrggbb`; any other spelling keeps `fallback`.
inline tessera::rendering::path::Rgba8 token_color(const tessera::app::AppHost& host,
                                                   std::string_view name,
                                                   tessera::rendering::path::Rgba8 fallback) {
    const std::optional<std::string_view> value = host.theme_token(name);
    std::uint32_t rgb = 0;
    if (!value || value->size() != 7 || value->front() != '#' ||
        std::from_chars(value->data() + 1, value->data() + 7, rgb, 16).ptr != value->data() + 7) {
        return fallback;
    }
    return {static_cast<std::uint8_t>(rgb >> 16), static_cast<std::uint8_t>(rgb >> 8),
            static_cast<std::uint8_t>(rgb), 255};
}

inline ChartColors chart_colors(const tessera::app::AppHost& host) {
    ChartColors colors;
    colors.accent = token_color(host, "--accent", colors.accent);
    colors.success = token_color(host, "--success", colors.success);
    colors.warning = token_color(host, "--warning", colors.warning);
    colors.danger = token_color(host, "--danger", colors.danger);
    return colors;
}

inline tessera::ui::chart::LineChartConfig line_config(float value_max,
                                                       tessera::rendering::path::Rgba8 color) {
    tessera::ui::chart::LineChartConfig config;
    config.width = 320;
    config.height = 144;
    config.pixels_per_second = 20.0;
    config.value_min = 0.0F;
    config.value_max = value_max;
    config.stroke =
        tessera::rendering::path::StrokeStyle{color, 2.0F, tessera::rendering::path::LineCap::round,
                                              tessera::rendering::path::LineJoin::round, 4.0F};
    return config;
}

inline void seed_trend(tessera::ui::chart::ChartSeriesRing& ring) {
    // 2 s spacing at 20 px/s puts the 9 samples across 320 px, so the line spans the plot
    // instead of bunching at its left edge (the raster maps time to columns, not count).
    double time = 0.0;
    for (const float value : kTrendValues) {
        (void)ring.append(tessera::ui::chart::ChartSample{time, value});
        time += 2.0;
    }
}

// The five boxes of ChartsPage.
inline std::vector<HostedSurface>
charts_page_surfaces(tessera::rendering::rhi::Device& device,
                     tessera::rendering::path::PathRasterizer& rasterizer,
                     const ChartColors& theme) {
    std::array<std::unique_ptr<tessera::ui::chart::ChartSurface>, 5> result;
    result[0] = tessera::ui::chart::ChartSurface::make_line(
        device, rasterizer, line_config(100.0F, theme.accent), 64, "CPU load");
    seed_trend(result[0]->series());
    result[1] = tessera::ui::chart::ChartSurface::make_area(
        device, rasterizer, line_config(100.0F, theme.accent), 64, "Memory use");
    seed_trend(result[1]->series());
    tessera::ui::chart::SparklineConfig spark;
    spark.width = 120;
    spark.height = 32;
    spark.stroke = tessera::rendering::path::StrokeStyle{
        theme.success, 1.5F, tessera::rendering::path::LineCap::round,
        tessera::rendering::path::LineJoin::round, 4.0F};
    result[2] = tessera::ui::chart::ChartSurface::make_sparkline(device, rasterizer, spark, 64,
                                                                 "Requests trend");
    seed_trend(result[2]->series());
    const std::array<tessera::rendering::path::Rgba8, 4> colors{theme.accent, theme.success,
                                                                theme.warning, theme.danger};
    const std::array<std::string, 4> labels{"Healthy", "Peak", "Degraded", "Down"};
    const std::array<float, 4> values{42.0F, 27.0F, 19.0F, 12.0F};
    tessera::ui::chart::PieChartConfig pie;
    pie.width = 160;
    pie.height = 160;
    pie.colors.assign(colors.begin(), colors.end());
    pie.labels.assign(labels.begin(), labels.end());
    result[3] =
        tessera::ui::chart::ChartSurface::make_pie(device, rasterizer, pie, "Traffic share");
    tessera::ui::chart::PieChartConfig donut = pie;
    donut.inner_ratio = 0.55F;
    result[4] =
        tessera::ui::chart::ChartSurface::make_pie(device, rasterizer, donut, "Storage share");
    for (std::size_t index = 0; index < values.size(); ++index) {
        (void)result[3]->set_value(index, values[index]);
        (void)result[4]->set_value(index, values[index]);
    }
    std::vector<HostedSurface> surfaces;
    const std::array<const char*, 5> ids{"cpu-chart", "mem-chart", "requests-spark", "share-pie",
                                         "share-donut"};
    for (std::size_t index = 0; index < ids.size(); ++index) {
        surfaces.push_back({ids[index], std::move(result[index])});
    }
    return surfaces;
}

// The Sankey box of MarksPage: a household budget, 360 by 240 like the component's surface box. No
// text engine is lent to this host, so the diagram is unlabelled; the box carries the links as
// text.
inline std::vector<HostedSurface>
marks_page_surfaces(tessera::rendering::rhi::Device& device,
                    tessera::rendering::path::PathRasterizer& rasterizer,
                    const ChartColors& theme) {
    tessera::ui::chart::SankeyChartConfig config;
    config.width = 360;
    config.height = 240;
    config.spec.data.nodes = {
        {"wages", "Wages", theme.accent},    {"rent", "Rent received", theme.success},
        {"budget", "Budget", theme.warning}, {"housing", "Housing", theme.danger},
        {"food", "Food", theme.accent},      {"savings", "Savings", theme.success}};
    config.spec.data.links = {{"wages", "budget", 60},
                              {"rent", "budget", 20},
                              {"budget", "housing", 35},
                              {"budget", "food", 20},
                              {"budget", "savings", 25}};
    std::vector<HostedSurface> surfaces;
    surfaces.push_back({"budget-sankey", tessera::ui::chart::ChartSurface::make_sankey(
                                             device, rasterizer, config, "Household budget")});
    return surfaces;
}

// Whether a page has surface boxes the driver must fill, and the surfaces that fill them.
template<typename Page>
inline constexpr bool kHostsCharts =
    std::is_same_v<Page, ChartsPage> || std::is_same_v<Page, MarksPage>;

template<typename Page>
std::vector<HostedSurface> chart_surfaces(tessera::rendering::rhi::Device& device,
                                          tessera::rendering::path::PathRasterizer& rasterizer,
                                          const ChartColors& theme) {
    if constexpr (std::is_same_v<Page, MarksPage>) {
        return marks_page_surfaces(device, rasterizer, theme);
    } else {
        return charts_page_surfaces(device, rasterizer, theme);
    }
}

class ChartsHost final : public tessera::ui::frame::TickHost {
public:
    ChartsHost(tessera::rendering::rhi::Device& device, tessera::ui::Node& root,
               std::vector<HostedSurface> surfaces)
        : device_(&device),
          surfaces_(std::move(surfaces)) {
        tessera::ui::chart::ChartHostConfig config;
        config.a11y_interval_seconds = 0.0;
        host_ = std::make_unique<tessera::ui::chart::ChartSurfaceHost>(config);
        host_->set_in_pass_paint(true);
        for (const HostedSurface& hosted : surfaces_) {
            (void)host_->attach_by_id(root, hosted.id, *hosted.surface);
        }
        ticked_ = host_->tick(0.0, &device);
    }

    ChartsHost(const ChartsHost&) = delete;
    ChartsHost& operator=(const ChartsHost&) = delete;

    // frame::TickHost: forward reduced motion to the surfaces; report awake while any surface
    // still animates so the loop keeps drawing (static gallery data settles at once).
    void set_reduced_motion(bool enabled) override {
        if (enabled == reduced_motion_) {
            return;
        }
        reduced_motion_ = enabled;
        for (const HostedSurface& hosted : surfaces_) {
            hosted.surface->set_reduced_motion(enabled);
        }
    }

    bool advance(double dt_seconds) override {
        if (host_ == nullptr) {
            return false;
        }
        ticked_ = host_->tick(dt_seconds, device_);
        return ticked_.animating != 0;
    }

    void detach(tessera::ui::Node& root) {
        if (host_ == nullptr) {
            return;
        }
        for (const HostedSurface& hosted : surfaces_) {
            detach_by_id(root, hosted.id);
        }
    }

    [[nodiscard]] std::size_t attached() const noexcept {
        return host_ != nullptr ? host_->size() : 0;
    }

    // The in-pass paint hook the driver registers on the AppHost, so each chart draws in its
    // node's own paint slot (docs/specs/chart-line-v1.md section 9).
    [[nodiscard]] tessera::ui::paint::NodePaintHook* paint_hook() noexcept {
        return host_.get();
    }

private:
    void detach_by_id(tessera::ui::Node& node, const std::string& id) {
        if (node.element_id() == id) {
            host_->detach(node);
            return;
        }
        for (const auto& child : node.children()) {
            detach_by_id(*child, id);
        }
    }

    tessera::rendering::rhi::Device* device_ = nullptr;
    std::vector<HostedSurface> surfaces_;
    std::unique_ptr<tessera::ui::chart::ChartSurfaceHost> host_;
    tessera::ui::chart::ChartHostTick ticked_{};
    bool reduced_motion_ = false;
};

} // namespace gallery

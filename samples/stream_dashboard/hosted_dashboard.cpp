// SPDX-License-Identifier: MIT

#include "hosted_dashboard.hpp"
#include "stream_load.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace tessera::samples::stream {
namespace {

namespace rhi = tessera::rendering::rhi;
namespace chart = tessera::ui::chart;
using namespace load;

// Pixels per scripted sample along the time axis: 276 px of plot show about 162 samples. The ring
// holds more than the window so the visible columns are never truncated (which would force a full
// redraw on every append).
constexpr double kPixelsPerSample = 1.7;
constexpr std::size_t kRingSamples = 256;
constexpr const char* kLabels[kChartCount] = {"Requests", "Latency", "Errors", "Queue depth"};

constexpr ui::NodeId kHeaderId = 2;
constexpr ui::NodeId kMeterTrackId = 3;
constexpr ui::NodeId kMeterFillId = 4;
constexpr ui::NodeId kCardBase = 10; // card i = 10 + 8 * i; grid 1..3, chart = +4

[[nodiscard]] std::string css(const rhi::Color& c) {
    char buffer[16];
    std::snprintf(
        buffer, sizeof(buffer), "#%02x%02x%02x", static_cast<unsigned>(c.r * 255.0f + 0.5f),
        static_cast<unsigned>(c.g * 255.0f + 0.5f), static_cast<unsigned>(c.b * 255.0f + 0.5f));
    return buffer;
}

[[nodiscard]] chart::LineChartConfig config_for(std::size_t index) {
    const rhi::Rect plot = plot_for(index);
    chart::LineChartConfig c;
    c.width = static_cast<std::uint32_t>(plot.width);
    c.height = static_cast<std::uint32_t>(plot.height);
    c.pixels_per_second = kPixelsPerSample;
    c.value_min = 0.0f;
    c.value_max = 100.0f;
    const auto stroke = [&](std::size_t series) {
        const rhi::Color& k = kSeriesColors[index][series];
        return rendering::path::StrokeStyle{
            rendering::path::Rgba8{static_cast<std::uint8_t>(k.r * 255.0f + 0.5f),
                                   static_cast<std::uint8_t>(k.g * 255.0f + 0.5f),
                                   static_cast<std::uint8_t>(k.b * 255.0f + 0.5f), 255},
            2.0f, rendering::path::LineCap::round, rendering::path::LineJoin::round, 4.0f};
    };
    c.stroke = stroke(0);
    chart::LineSeriesStyle second;
    second.stroke = stroke(1);
    c.extra_series.push_back(second);
    return c;
}

} // namespace

HostedStreamDashboard::HostedStreamDashboard(rhi::Device& device,
                                             rendering::path::PathRasterizer& rasterizer)
    : device_(&device),
      root_(1) {
    root_.set_bounds({0.0f, 0.0f, static_cast<float>(kWidth), static_cast<float>(kHeight)});
    set_color(1, kBackground);

    ui::Node& header = root_.add_child(std::make_unique<ui::Node>(kHeaderId));
    header.set_bounds({0.0f, 0.0f, static_cast<float>(kWidth), 32.0f});
    set_color(kHeaderId, kHeader);
    ui::Node& track = root_.add_child(std::make_unique<ui::Node>(kMeterTrackId));
    track.set_bounds(kMeterTrack);
    set_color(kMeterTrackId, kTrack);
    meter_fill_ = &root_.add_child(std::make_unique<ui::Node>(kMeterFillId));
    meter_fill_->set_bounds({kMeterTrack.x, kMeterTrack.y, 0.0f, kMeterTrack.height});
    set_color(kMeterFillId, kMeterOk);

    for (std::size_t i = 0; i < kChartCount; ++i) {
        const ui::NodeId base = kCardBase + 8 * static_cast<ui::NodeId>(i);
        ui::Node& card = root_.add_child(std::make_unique<ui::Node>(base));
        card.set_bounds(kCards[i]);
        set_color(base, kCard);
        const rhi::Rect plot = plot_for(i);
        for (int line = 1; line < 4; ++line) {
            ui::Node& grid =
                root_.add_child(std::make_unique<ui::Node>(base + static_cast<ui::NodeId>(line)));
            grid.set_bounds({plot.x, plot.y + plot.height * static_cast<float>(line) * 0.25f,
                             plot.width, 1.0f});
            set_color(base + static_cast<ui::NodeId>(line), kGrid);
        }
        ui::Node& chart_node = root_.add_child(std::make_unique<ui::Node>(base + 4));
        chart_node.set_bounds(plot);
        surfaces_[i] = chart::ChartSurface::make_line(device, rasterizer, config_for(i),
                                                      kRingSamples, kLabels[i]);
        (void)host_.attach(chart_node, *surfaces_[i]);
        for (std::size_t series = 0; series < kSeriesPerChart; ++series) {
            rng_[i][series] = 0x9E3779B9U + static_cast<std::uint32_t>(i * 16 + series);
        }
    }
    host_.set_in_pass_paint(true);
}

HostedStreamDashboard::~HostedStreamDashboard() {
    // Charts hold nodes the host borrows: detach before root_ is destroyed.
    for (auto& child : root_.children()) {
        host_.detach(*child);
    }
}

void HostedStreamDashboard::set_color(ui::NodeId id, const rhi::Color& color) {
    colors_[id] = css(color);
}

ui::style::ComputedStyle HostedStreamDashboard::compute(const ui::Node& node) {
    ui::style::ComputedStyle style;
    const auto found = colors_.find(node.id());
    if (found != colors_.end()) {
        style.set("background-color", found->second);
    }
    return style;
}

void HostedStreamDashboard::step() {
    for (std::size_t i = 0; i < kChartCount; ++i) {
        const Schedule& schedule = kSchedule[i];
        if (frame_ % schedule.period != 0) {
            continue;
        }
        for (std::uint32_t n = 0; n < schedule.samples; ++n) {
            const std::uint64_t index = counters_[i]++;
            for (std::size_t series = 0; series < kSeriesPerChart; ++series) {
                (void)surfaces_[i]->series(series).append(
                    {static_cast<double>(index),
                     load_value(schedule, series, index, rng_[i][series])});
            }
        }
    }
    tick_ = host_.tick(1.0 / 60.0, device_);

    // The meter shows how much texture the last frame uploaded, as a share of every chart texture.
    std::uint64_t total = 0;
    for (const auto& surface : surfaces_) {
        total += static_cast<std::uint64_t>(surface->width()) * surface->height() * 4U;
    }
    const float share =
        static_cast<float>(std::min<std::uint64_t>(tick_.bytes, total)) / static_cast<float>(total);
    const float width = std::floor(share * kMeterTrack.width);
    meter_fill_->set_bounds({kMeterTrack.x, kMeterTrack.y, width, kMeterTrack.height});
    set_color(kMeterFillId, width > kMeterTrack.width * 0.5f ? kMeterBusy : kMeterOk);
    ++frame_;
}

void HostedStreamDashboard::paint(ui::paint::PaintSink& sink) {
    ui::paint::PaintContext context;
    context.node_hook = &host_;
    (void)ui::paint::paint_scene(root_, *this, sink, context);
}

} // namespace tessera::samples::stream

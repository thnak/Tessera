// SPDX-License-Identifier: MIT
//
// The streaming dashboard on ChartSurface + ChartSurfaceHost (issues #1111, #1117): the same
// scripted load, layout and colours as StreamDashboard, but each panel is one two-series path-drawn
// ChartSurface hosted in its card node and painted in-pass, so the scene is an ordinary node tree
// painted by paint_scene. It needs an RHI device (the surfaces own textures) and a PathRasterizer
// (ThorVG draws the polylines), so unlike StreamDashboard it is not renderer-agnostic: its goldens
// are recorded on lavapipe (tests/gpu/hosted_dashboard_golden_tests.cpp). The chart code is
// allocation-free in steady state; the rasterizer seam is not (docs/specs/chart-line-v1.md
// section 6), so StreamDashboard keeps the zero-allocation proof.

#pragma once

#include "stream_dashboard.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/ui/chart/chart_surface.hpp"
#include "tessera/ui/chart/chart_surface_host.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/node.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>

namespace tessera::samples::stream {

class HostedStreamDashboard final : public ui::paint::StyleProvider {
public:
    // Throws what ChartSurface construction throws (a refused texture). `device` and `rasterizer`
    // must outlive the dashboard.
    HostedStreamDashboard(rendering::rhi::Device& device,
                          rendering::path::PathRasterizer& rasterizer);
    ~HostedStreamDashboard() override;
    HostedStreamDashboard(const HostedStreamDashboard&) = delete;
    HostedStreamDashboard& operator=(const HostedStreamDashboard&) = delete;

    // One frame of the scripted load: appends the scheduled samples to the surfaces and ticks the
    // host (which updates the changed textures and marks their nodes dirty).
    void step();

    // Paints the whole scene, charts in-pass. Returns the host's chart count painted (quads).
    void paint(ui::paint::PaintSink& sink);

    [[nodiscard]] std::uint64_t frame() const noexcept {
        return frame_;
    }
    // Texel bytes the last step() uploaded, and the failed updates it saw.
    [[nodiscard]] const ui::chart::ChartHostTick& last_tick() const noexcept {
        return tick_;
    }
    [[nodiscard]] ui::chart::ChartSurface& surface(std::size_t index) noexcept {
        return *surfaces_[index];
    }
    [[nodiscard]] const ui::chart::ChartSurfaceHost& host() const noexcept {
        return host_;
    }
    [[nodiscard]] const ui::Node& root() const noexcept {
        return root_;
    }

    // StyleProvider: node id -> background colour, nothing else.
    [[nodiscard]] ui::style::ComputedStyle compute(const ui::Node& node) override;

private:
    void set_color(ui::NodeId id, const rendering::rhi::Color& color);

    rendering::rhi::Device* device_;
    std::array<std::unique_ptr<ui::chart::ChartSurface>, kChartCount> surfaces_;
    ui::Node root_;
    ui::Node* meter_fill_ = nullptr;
    std::array<std::uint64_t, kChartCount> counters_{};
    std::array<std::array<std::uint32_t, kSeriesPerChart>, kChartCount> rng_{};
    ui::chart::ChartSurfaceHost host_;
    ui::chart::ChartHostTick tick_;
    std::map<ui::NodeId, std::string> colors_;
    std::uint64_t frame_ = 0;
};

} // namespace tessera::samples::stream

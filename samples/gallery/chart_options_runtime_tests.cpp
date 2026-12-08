// SPDX-License-Identifier: MIT

// Headless contract of the options-object `Chart` component (docs/design/chart-options-api.md),
// through the generated `ChartOptionsPage`: each Chart is a `group` named by its label holding one
// surface `img` box with the id the host attaches by. Real options surfaces (null device, a
// recording rasterizer) are attached with `attach_by_id`; the host then publishes the per-point
// text alternative on the box. No GPU, no clock.

#include "ChartOptionsPage.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/chart_surface_host.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <expected>
#include <iostream>
#include <string>
#include <string_view>

namespace {

namespace ui = tessera::ui;
namespace chart = tessera::ui::chart;
namespace path = tessera::rendering::path;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string aria(const ui::Node& node, std::string_view name) {
    for (const ui::AriaAttribute& attribute : node.aria_attributes()) {
        if (attribute.name == name) {
            return std::string(attribute.value);
        }
    }
    return "<absent>";
}

bool has_class(const ui::Node& node, std::string_view name) {
    std::string_view rest = node.class_name();
    while (!rest.empty()) {
        const std::size_t end = rest.find(' ');
        if (rest.substr(0, end) == name) {
            return true;
        }
        rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
    }
    return false;
}

void walk(ui::Node& node, std::vector<ui::Node*>& out) {
    out.push_back(&node);
    for (const auto& child : node.children()) {
        walk(*child, out);
    }
}

class NullRasterizer final : public path::PathRasterizer {
public:
    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return "null";
    }
    [[nodiscard]] std::expected<path::RasterStats, path::RasterError>
    rasterize(std::span<const path::PathShape> shapes, const path::RasterTarget&) override {
        return path::RasterStats{static_cast<std::uint32_t>(shapes.size())};
    }
};

} // namespace

int main() {
    ui::Node root{1000};
    ui::UpdateScheduler scheduler;
    gallery::ChartOptionsPage page;
    page.build(root);
    page.attach_scheduler(scheduler);
    page.apply_props();
    scheduler.flush();
    std::vector<ui::Node*> nodes;
    walk(root, nodes);

    std::size_t groups = 0;
    std::size_t surfaces = 0;
    for (const ui::Node* node : nodes) {
        check(!node->focusable(), "no chart part is focusable");
        if (has_class(*node, "tchartx")) {
            ++groups;
            check(node->role() == "group" && !aria(*node, "aria-label").empty(),
                  "a Chart is a group with a name");
        }
        if (has_class(*node, "tchartx-surface")) {
            ++surfaces;
            check(node->role() == "img" && !aria(*node, "aria-label").empty(),
                  "the surface box is a named img");
            check(node->element_id() == "opt-bar" || node->element_id() == "opt-stacked" ||
                      node->element_id() == "opt-scatter",
                  "the surface box carries the id the host attaches by");
        }
    }
    check(groups == 3 && surfaces == 3, "three Charts, each with one surface box");

    auto device =
        tessera::rendering::null::create_null_device(tessera::rendering::rhi::DeviceDesc{});
    NullRasterizer rasterizer;
    chart::ChartSpec spec;
    spec.type = chart::ChartType::Bar;
    spec.options.xaxis.categories = {"Q1", "Q2"};
    spec.series = {{"Revenue", {10, -5}, {}}};
    chart::OptionsChartConfig config;
    config.width = 360;
    config.height = 220;
    config.spec = spec;
    auto bar = chart::ChartSurface::make_options(*device, rasterizer, config,
                                                 "Revenue and cost by quarter");
    chart::ChartHostConfig host_config;
    host_config.a11y_interval_seconds = 0.0;
    chart::ChartSurfaceHost host(host_config);
    check(host.attach_by_id(root, "opt-bar", *bar), "the options surface attaches by id");
    check(!host.attach_by_id(root, "missing", *bar), "an unknown id does not attach");
    (void)host.tick(0.016, device.get());
    for (const ui::Node* node : nodes) {
        if (node->element_id() == "opt-bar") {
            check(node->role() == "img" &&
                      aria(*node, "aria-label") == "Revenue and cost by quarter",
                  "the attached box is an img named by the surface");
            const std::string text = aria(*node, "aria-description");
            check(text.find("Revenue: Q1 10, Q2 -5") != std::string::npos,
                  "per-point data is published on the box: " + text);
        }
    }

    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "chart_options_runtime: ok\n";
    return 0;
}

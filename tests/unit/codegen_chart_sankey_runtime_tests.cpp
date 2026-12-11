// SPDX-License-Identifier: MIT

// The Sankey `Chart` records and the `SankeyChart` frame end to end under `TestApp` (issue #1614):
// the real `packages/tessera-ui/Chart.tsx` and `SankeyChart.tsx` are compiled by the
// `codegen_chart_sankey_emit` tool, built and mounted by `TestApp`; `sankey_spec_from_records`
// turns what the generated `Chart` holds into a `SankeySpec`; real Sankey surfaces (null device, a
// null rasterizer) are attached with `attach_by_id`; the deterministic clock drives the update
// tween; and the box carries the accessibility text. No GPU, no wall clock.

#include "ChartSankeyPage.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/chart/chart_sankey_record.hpp"
#include "tessera/ui/chart/chart_surface_host.hpp"

#include <cmath>
#include <expected>
#include <memory>
#include <string>
#include <string_view>

namespace {

namespace chart = tessera::ui::chart;
namespace path = tessera::rendering::path;
namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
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

class SankeyApp final : public tessera::testing::TestApp {
public:
    void build_scene() override {
        mount(page);
    }
    demo::ChartSankeyPage page;
};

std::string aria(const ui::Node& node, std::string_view name) {
    for (const ui::AriaAttribute& attribute : node.aria_attributes()) {
        if (attribute.name == name) {
            return std::string(attribute.value);
        }
    }
    return "<absent>";
}

const ui::Node* find_id(const ui::Node& node, std::string_view id) {
    if (node.element_id() == id) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const ui::Node* hit = find_id(*child, id)) {
            return hit;
        }
    }
    return nullptr;
}

bool same(path::Rgba8 a, path::Rgba8 b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

void records(const chart::SankeyRecordResult& r) {
    const chart::SankeyChartOptions& o = r.spec.options;
    check(r.diagnostics.size() == 1 && r.diagnostics[0].path == "series.nodes.color" &&
              r.diagnostics[0].severity == chart::ChartDiagnosticSeverity::Warning,
          "only the bad node colour is a diagnostic");
    check(o.align == chart::SankeyAlign::Left && o.node_width == 12.0f && o.node_padding == 10.0f &&
              o.loop_back_edges && !o.gradient && o.show_values &&
              std::abs(o.link_opacity - 0.6f) < 1e-6f,
          "the sankey group arrives");
    check(o.dark && !o.tooltip && !o.labels, "theme, tooltip and data labels arrive");
    check(o.animations.enabled && o.animations.dynamic_speed_ms == 200.0,
          "naming animations turns the update tween on with its speed");
    const auto& nodes = r.spec.data.nodes;
    check(nodes.size() == 4 && nodes[0].id == "wages" && nodes[0].label == "Wages" &&
              nodes[1].label.empty(),
          "nodes keep ids and optional labels");
    check(same(nodes[0].color, {0x3b, 0x82, 0xf6, 255}) &&
              same(nodes[1].color, {0xfa, 0xcc, 0x15, 255}) &&
              same(nodes[2].color, {0x3b, 0x82, 0xf6, 255}) &&
              same(nodes[3].color, {0xef, 0x44, 0x44, 255}),
          "a named colour wins; others cycle options.colors, a bad one keeps the palette colour");
    check(r.spec.data.links.size() == 3 && r.spec.data.links[1].source == "budget" &&
              r.spec.data.links[1].target == "rent" && r.spec.data.links[1].value == 35.0,
          "links keep their ends and value");
}

} // namespace

int main() {
    SankeyApp app;
    app.build();

    const demo::Chart& c = app.page.child_3();
    const chart::SankeyRecordResult result =
        chart::sankey_spec_from_records(c.type(), c.options(), c.series());
    records(result);
    check(chart::is_sankey_type_name(c.type()) && !chart::is_sankey_type_name("bar"),
          "the type names a Sankey");
    const chart::SankeyRecordResult bad =
        chart::sankey_spec_from_records("flow", c.options(), c.series());
    check(!bad.diagnostics.empty() &&
              bad.diagnostics[0].severity == chart::ChartDiagnosticSeverity::Error,
          "a non-Sankey type is an Error diagnostic");

    // The SankeyChart frame: a group named by label around one img surface box with the id.
    const ui::Node* box = find_id(app.root(), "energy");
    check(box != nullptr && box->role() == "img" && aria(*box, "aria-label") == "Energy flow",
          "the surface box is an img named by the label");
    check(box != nullptr && box->parent() != nullptr && box->parent()->role() == "group" &&
              aria(*box->parent(), "aria-label") == "Energy flow" && !box->focusable(),
          "the frame is a group named by the label; nothing is focusable");

    auto device =
        tessera::rendering::null::create_null_device(tessera::rendering::rhi::DeviceDesc{});
    NullRasterizer rasterizer;
    chart::ChartHostConfig host_config;
    host_config.a11y_interval_seconds = 0.0;
    chart::ChartSurfaceHost host(host_config);
    chart::SankeyChartConfig config;
    config.width = 360;
    config.height = 240;
    config.spec = result.spec;
    auto energy = chart::ChartSurface::make_sankey(*device, rasterizer, config, "Energy flow");
    auto budget = chart::ChartSurface::make_sankey(*device, rasterizer, config, "Budget");
    check(host.attach_by_id(app.root(), "energy", *energy), "a Sankey surface attaches by id");
    check(host.attach_by_id(app.root(), "budget", *budget), "and to the options chart's box");
    for (int frame = 0; frame < 4; ++frame) {
        app.advance(1.0 / 60.0);
        (void)host.tick(1.0 / 60.0, device.get());
    }
    check(!energy->animating() && !host.animating(), "a static Sankey wakes nothing");
    check(aria(*box, "aria-description")
              .starts_with("Sankey diagram, 4 nodes, 3 links. Wages to budget 60; "),
          "the box carries the link list as its value text: " + aria(*box, "aria-description"));
    check(
        energy->accessibility().data_table.starts_with("Source\tTarget\tValue\nWages\tbudget\t60"),
        "the data table lists the links");

    // set_spec tweens by node id until the tween ends; then the host has nothing to wake for.
    chart::SankeySpec next = result.spec;
    next.data.links[1].value = 50.0;
    check(energy->sankey() != nullptr && energy->sankey()->set_spec(next), "set_spec is accepted");
    check(energy->animating(), "a data change tweens");
    for (int frame = 0; frame < 30 && energy->animating(); ++frame) {
        app.advance(1.0 / 60.0);
        (void)host.tick(1.0 / 60.0, device.get());
    }
    check(!energy->animating() && !host.animating(), "the update tween settles");
    check(aria(*box, "aria-description").find("budget to Rent 50") != std::string::npos,
          "the value text follows the new spec");

    // Reduced motion: the next change shows its end state at once.
    energy->set_reduced_motion(true);
    next.data.links[2].value = 5.0;
    (void)energy->sankey()->set_spec(next);
    check(!energy->animating(), "reduced motion skips the tween");
    check(budget->sankey() != nullptr && budget->series_count() == 0,
          "a Sankey surface has no series ring");

    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "chart_sankey_runtime: ok\n";
    return 0;
}

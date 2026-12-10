// SPDX-License-Identifier: MIT

// The map `Chart` records end to end under `TestApp` (docs/design/chart-map-family.md section 10):
// the real `packages/tessera-ui/Chart.tsx` and `samples/gallery/ChartMapsPage.tsx` are compiled by
// the `codegen_chart_map_emit` tool (`<Chart type options series />` with the map records), built
// and mounted by `TestApp`, `map_spec_from_records` turns what each generated `Chart` holds into a
// `MapSpec`, real map surfaces (null device, a recording rasterizer) are attached with
// `attach_by_id`, and the deterministic clock drives the animation: the choropleth reveals and goes
// idle, the arcs keep their flow beads until reduced motion parks them, and the per-region text is
// published on the box. No GPU, no wall clock.

#include "ChartMapsPage.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/chart/chart_map_record.hpp"
#include "tessera/ui/chart/chart_surface_host.hpp"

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

class MapsApp final : public tessera::testing::TestApp {
public:
    void build_scene() override {
        mount(page);
    }
    demo::ChartMapsPage page;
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

chart::MapRecordResult map(const demo::Chart& c) {
    return chart::map_spec_from_records(c.type(), c.options(), c.series());
}

} // namespace

int main() {
    MapsApp app;
    app.build();

    const chart::MapRecordResult choropleth = map(app.page.child_3());
    const chart::MapRecordResult bubble = map(app.page.child_4());
    const chart::MapRecordResult hex = map(app.page.child_5());
    const chart::MapRecordResult pixel = map(app.page.child_6());
    const chart::MapRecordResult arcs = map(app.page.child_7());
    const chart::MapRecordResult drill = map(app.page.child_8());
    const chart::MapRecordResult cluster = map(app.page.child_9());

    for (const chart::MapRecordResult* r :
         {&choropleth, &bubble, &hex, &pixel, &arcs, &drill, &cluster}) {
        check(r->diagnostics.empty(), "the page's records map without diagnostics");
    }
    check(choropleth.spec.kind == chart::MapKind::Choropleth && choropleth.spec.data.size() == 9 &&
              choropleth.spec.data[4].key == "EMB" && choropleth.spec.data[4].value == 64.0,
          "a choropleth reads its regions");
    check(choropleth.spec.root_label == "Isles" &&
              choropleth.spec.options.title == "Visits by region" &&
              choropleth.spec.options.data_labels && choropleth.spec.options.animations.enabled &&
              choropleth.spec.options.animations.speed_ms == 600.0,
          "title, data labels, animations and the root label arrive");
    check(choropleth.spec.options.scale.low.r == 0xE1 &&
              choropleth.spec.options.scale.high.b == 0x9E,
          "the sequential scale colours parse");
    check(bubble.spec.kind == chart::MapKind::Bubble &&
              bubble.spec.options.bubble.max_radius == 22.0f && bubble.spec.data.size() == 5,
          "a bubble map reads regions and a place key, and its radius");
    check(hex.spec.options.layout == chart::MapLayout::Hex &&
              pixel.spec.options.layout == chart::MapLayout::Pixel &&
              pixel.spec.options.scale.use_ranges && pixel.spec.options.scale.ranges.size() == 3 &&
              pixel.spec.options.scale.ranges[2].name == "high",
          "layouts and range colours");
    check(arcs.spec.kind == chart::MapKind::Arcs && arcs.spec.flows.size() == 4 &&
              arcs.spec.flows[2].straight && arcs.spec.flows[3].via.size() == 1 &&
              arcs.spec.flows[3].via[0].lon == 8.0 && arcs.spec.flows[3].name == "Ferry" &&
              arcs.spec.options.beads == 3,
          "flows keep their ends, value, straight flag and via points");
    check(cluster.spec.options.cluster.enabled && cluster.spec.options.cluster.cell == 90.0f &&
              cluster.spec.options.cluster.shape == chart::MapClusterShape::Hex &&
              cluster.spec.options.cluster.min_points == 2 && !bubble.spec.options.cluster.enabled,
          "the cluster keys of geo arrive and are off by default");
    check(drill.spec.geometry == "isles-ald" && !drill.spec.options.drilldown,
          "geometry and drilldown");
    check(chart::validate_map_spec(choropleth.spec, *chart::map_sample_pack()).empty() &&
              chart::validate_map_spec(arcs.spec, *chart::map_sample_pack()).empty(),
          "the page's data joins the sample pack");

    // Bad names are diagnostics that keep the default.
    demo::Chart bad;
    chart::MapRecordResult none =
        chart::map_spec_from_records("relief", bad.options(), bad.series());
    check(!none.diagnostics.empty() &&
              none.diagnostics[0].severity == chart::ChartDiagnosticSeverity::Error,
          "an unknown map type is an Error diagnostic");
    check(chart::is_map_type_name("routes") && chart::is_map_type_name("bubbleMap") &&
              !chart::is_map_type_name("bubble"),
          "the cartesian bubble chart keeps its name");

    // Surfaces on the page's boxes, driven by TestApp's clock.
    auto device =
        tessera::rendering::null::create_null_device(tessera::rendering::rhi::DeviceDesc{});
    NullRasterizer rasterizer;
    chart::ChartHostConfig host_config;
    host_config.a11y_interval_seconds = 0.0;
    chart::ChartSurfaceHost host(host_config);
    struct Slot {
        const char* id;
        const chart::MapRecordResult* result;
        std::unique_ptr<chart::ChartSurface> surface;
    };
    Slot slots[] = {{"map-choropleth", &choropleth, nullptr},
                    {"map-bubble", &bubble, nullptr},
                    {"map-hex", &hex, nullptr},
                    {"map-pixel", &pixel, nullptr},
                    {"map-arcs", &arcs, nullptr},
                    {"map-drill", &drill, nullptr}};
    for (Slot& s : slots) {
        chart::MapConfig config;
        config.width = 360;
        config.height = 220;
        config.spec = s.result->spec;
        s.surface = chart::ChartSurface::make_map(*device, rasterizer, config, s.id);
        check(host.attach_by_id(app.root(), s.id, *s.surface), "a map surface attaches by id");
    }
    for (int frame = 0; frame < 90; ++frame) {
        app.advance(1.0 / 60.0);
        (void)host.tick(1.0 / 60.0, device.get());
    }
    check(!slots[0].surface->animating() && !slots[1].surface->animating() &&
              !slots[5].surface->animating(),
          "a map without flows settles after its reveal and wakes nothing");
    check(slots[4].surface->animating() && host.animating(),
          "the arcs keep their flow beads running");
    std::size_t arc_items = 0;
    std::size_t marker_items = 0;
    for (const chart::MapItem& item : slots[4].surface->map()->scene().items) {
        arc_items += item.kind == chart::MapItemKind::Arc ? 1 : 0;
        marker_items += item.kind == chart::MapItemKind::Marker ? 1 : 0;
    }
    check(arc_items == 4 && marker_items == 6, "four arcs and six markers");
    for (int frame = 0; frame < 30; ++frame) {
        app.advance(1.0 / 60.0);
        (void)host.tick(1.0 / 60.0, device.get());
    }
    check(slots[4].surface->animating(), "still beading after another half second");
    slots[4].surface->set_reduced_motion(true);
    (void)host.tick(1.0 / 60.0, device.get());
    check(!slots[4].surface->animating() && !host.animating(),
          "reduced motion parks the beads: the host has nothing to wake for");

    const ui::Node* box = find_id(app.root(), "map-choropleth");
    check(box != nullptr && aria(*box, "aria-description").find("Choropleth map of isles") == 0 &&
              aria(*box, "aria-description").find("Embervale 64") != std::string::npos,
          "the box carries the per-region text alternative");
    const ui::Node* arc_box = find_id(app.root(), "map-arcs");
    check(arc_box != nullptr &&
              aria(*arc_box, "aria-description").find("Aldmoor Quay to Ivywick Harbour 100") !=
                  std::string::npos,
          "the arcs box lists its flows");

    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "chart_maps_runtime: ok\n";
    return 0;
}

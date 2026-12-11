// SPDX-License-Identifier: MIT
//
// SankeyChartRaster and ChartSurface::make_sankey (sankey_chart.hpp, issue #1614): retained
// redraws, validation, hover dimming and readout, labels, the update tween and reduced motion, the
// text alternative and the surface wiring. A recording rasterizer counts shapes and a block font
// makes text deterministic.

#include "chart_text_support.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/chart_surface.hpp"
#include "tessera/ui/chart/sankey_chart.hpp"

#include <algorithm>
#include <expected>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace chart = tessera::ui::chart;
namespace path = tessera::rendering::path;
using tessera::test::chart_text::expect;

class CountingRasterizer final : public path::PathRasterizer {
public:
    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return "counting";
    }
    [[nodiscard]] std::expected<path::RasterStats, path::RasterError>
    rasterize(std::span<const path::PathShape> shapes, const path::RasterTarget&) override {
        ++calls;
        this->shapes += shapes.size();
        if (refuse) {
            return std::unexpected(path::RasterError::backend_failure);
        }
        return path::RasterStats{static_cast<std::uint32_t>(shapes.size())};
    }
    std::size_t calls = 0;
    std::size_t shapes = 0;
    bool refuse = false;
};

chart::SankeySpec budget() {
    chart::SankeySpec spec;
    spec.data.nodes = {{"wages", "Wages", {56, 189, 248, 255}},
                       {"budget", "Budget", {250, 204, 21, 255}},
                       {"rent", "Rent", {244, 114, 182, 255}},
                       {"food", "", {167, 139, 250, 255}}};
    spec.data.links = {{"wages", "budget", 60}, {"budget", "rent", 35}, {"budget", "food", 25}};
    return spec;
}

chart::SankeyChartConfig config(chart::SankeySpec spec,
                                const chart::ChartTextBackend* text = nullptr) {
    chart::SankeyChartConfig c;
    c.width = 320;
    c.height = 200;
    c.spec = std::move(spec);
    c.text.backend = text;
    return c;
}

path::PointF center_of(const chart::SankeyNodeLayout& n) {
    return {n.x + 0.5f * n.width, n.y + 0.5f * n.height};
}

void retained() {
    CountingRasterizer rec;
    expect(
        [&] {
            try {
                chart::SankeyChartRaster fine(rec, config(budget()));
                chart::SankeyChartConfig zero = config(budget());
                zero.width = 0;
                chart::SankeyChartRaster refused(rec, zero);
            } catch (const std::invalid_argument&) {
                return true;
            }
            return false;
        }(),
        "a zero raster is refused");
    chart::SankeyChartRaster r(rec, config(budget()));
    const chart::ChartRasterUpdate first = r.update();
    expect(first.changed && first.full && !first.failed, "the first update draws everything");
    expect(rec.shapes > 0, "ribbons and nodes reach the rasterizer");
    expect(!r.update().changed, "nothing changed: no redraw");
    r.invalidate();
    expect(r.update().changed, "invalidate redraws");
    rec.refuse = true;
    r.invalidate();
    expect(r.update().failed, "a refused draw is reported");
    rec.refuse = false;
    expect(r.update().changed, "and retried on the next update");
    expect(r.layout().nodes.size() == 4 && r.layout().links.size() == 3, "the layout is kept");
    expect(r.layout().nodes[0].x == 0.0f &&
               r.layout().nodes[2].x + r.layout().nodes[2].width == 320.0f,
           "the layout fills the raster width (justify)");
}

void validation() {
    chart::SankeySpec spec = budget();
    spec.options.node_width = 0.0f;
    spec.options.link_opacity = 2.0f;
    spec.data.links.push_back({"wages", "nowhere", 4});
    const std::vector<chart::ChartDiagnostic> d = chart::validate_sankey_spec(spec);
    const auto has = [&](std::string_view code, std::string_view where) {
        return std::ranges::any_of(d, [&](const chart::ChartDiagnostic& x) {
            return x.code == code && x.path == where &&
                   x.severity == chart::ChartDiagnosticSeverity::Warning;
        });
    };
    expect(has(chart::kChartSankeyOption, "options.sankey.nodeWidth") &&
               has(chart::kChartSankeyOption, "options.sankey.linkOpacity"),
           "bad options are warnings");
    expect(has(chart::kChartSankeyUnknownNode, "series.links[3].target"),
           "a dropped link is a warning with its record path");
    expect(chart::validate_sankey_spec(budget()).empty(), "a clean spec has no diagnostic");
    CountingRasterizer rec;
    chart::SankeyChartRaster r(rec, config(spec));
    expect(r.update().changed && r.layout().links.size() == 3 && r.layout().nodes[0].width == 16.0f,
           "a bad spec still draws what is valid, with the default node width");
    expect(chart::sankey_align_from_name("center") == chart::SankeyAlign::Center &&
               !chart::sankey_align_from_name("middle").has_value(),
           "alignment names");
    const path::Rgba8 colors[] = {{1, 2, 3, 255}, {4, 5, 6, 255}};
    expect(chart::sankey_node_palette_color(3, colors, false).r == 4 &&
               chart::sankey_node_palette_color(0, {}, true).r !=
                   chart::sankey_node_palette_color(0, {}, false).r,
           "the node palette cycles the colours, else the theme palette");
}

void hover() {
    tessera::test::chart_text::BlockBackend font;
    CountingRasterizer rec;
    chart::SankeyChartRaster r(rec, config(budget(), &font));
    (void)r.update();
    const std::vector<std::uint8_t> plain(r.pixels().begin(), r.pixels().end());
    const path::PointF rent = center_of(r.layout().nodes[2]);
    expect(r.set_hover_point(rent), "hovering a node changes the hover");
    expect(r.hovered().kind == chart::SankeyHit::Kind::Node && r.hovered().index == 2,
           "the node under the point is hovered");
    expect(!r.animating(), "without animations the dimming is immediate");
    (void)r.update();
    const chart::SankeyScene& s = r.scene();
    expect(s.nodes[2].opacity == 1.0f && s.nodes[1].opacity == 1.0f &&
               s.nodes[0].opacity == 0.25f && s.links[1].opacity == 1.0f &&
               s.links[2].opacity == 0.25f,
           "the node, its link and its neighbour stay; the rest dims");
    const std::vector<std::string> lines = r.tooltip_lines();
    expect(lines.size() == 2 && lines[0] == "Rent" && lines[1] == "In 35", "the node readout");
    expect(!std::ranges::equal(plain, r.pixels()), "the readout is composited");
    expect(r.set_hover_point({rent.x, rent.y + 1.0f}), "the readout follows the pointer");
    expect(!r.set_hover_point({rent.x, rent.y + 1.0f}), "the same point changes nothing");
    expect(r.clear_hover() && !r.clear_hover(), "clearing twice changes once");
    (void)r.update();
    expect(r.scene().nodes[0].opacity == 1.0f && r.tooltip_lines().empty(), "all restored");

    chart::SankeySpec quiet = budget();
    quiet.options.tooltip = false;
    chart::SankeyChartRaster q(rec, config(quiet, &font));
    (void)q.set_hover_point(center_of(q.layout().nodes[2]));
    expect(q.tooltip_lines().empty(), "tooltips can be turned off");
}

void labels() {
    tessera::test::chart_text::BlockBackend font;
    CountingRasterizer rec;
    chart::SankeyChartRaster bare(rec, config(budget()));
    chart::SankeyChartRaster texty(rec, config(budget(), &font));
    chart::SankeySpec off = budget();
    off.options.labels = false;
    chart::SankeyChartRaster unlabeled(rec, config(off, &font));
    (void)bare.update();
    (void)texty.update();
    (void)unlabeled.update();
    expect(!std::ranges::equal(bare.pixels(), texty.pixels()), "labels are composited");
    expect(std::ranges::equal(bare.pixels(), unlabeled.pixels()), "labels can be turned off");
}

void animation() {
    CountingRasterizer rec;
    chart::SankeySpec spec = budget();
    spec.options.animations.enabled = true;
    chart::SankeyChartRaster r(rec, config(spec));
    expect(!r.animating(), "the first frame shows at once");
    (void)r.update();
    spec.data.links[1].value = 70;
    expect(r.set_spec(spec), "set_spec is accepted");
    expect(r.animating(), "a data change tweens");
    (void)r.update();
    const float before = r.scene().links[1].ribbon.width;
    expect(r.advance(100.0) && r.update().changed, "advance moves the frame");
    expect(r.scene().links[1].ribbon.width > before, "the ribbon grows towards its value");
    expect(!r.advance(0.0) && !r.advance(-1.0), "a non-positive step does nothing");
    (void)r.advance(5000.0);
    (void)r.update();
    expect(!r.animating() && r.scene().links[1].ribbon.width == r.layout().links[1].width,
           "the tween ends on the layout");
    expect(!r.advance(16.0), "an idle tween does nothing");
    r.set_reduced_motion(true);
    spec.data.links[1].value = 10;
    (void)r.set_spec(spec);
    expect(!r.animating(), "reduced motion shows the end state at once");
}

void text_alternative() {
    CountingRasterizer rec;
    chart::SankeyChartRaster r(rec, config(budget()));
    expect(r.describe() == "Sankey diagram, 4 nodes, 3 links. Wages to Budget 60; Budget to Rent "
                           "35; Budget to food 25",
           "the value text lists every link");
    expect(r.data_table_text() ==
               "Source\tTarget\tValue\nWages\tBudget\t60\nBudget\tRent\t35\nBudget\tfood\t25",
           "the data table");
    chart::SankeySpec big;
    for (int i = 0; i < 70; ++i) {
        big.data.nodes.push_back({"s" + std::to_string(i), "", {}});
        big.data.nodes.push_back({"t" + std::to_string(i), "", {}});
        big.data.links.push_back({"s" + std::to_string(i), "t" + std::to_string(i), 1});
    }
    chart::SankeyChartRaster b(rec, config(big));
    expect(b.describe().ends_with("; and 6 more"), "a long link list is capped");
}

void surface() {
    auto device =
        tessera::rendering::null::create_null_device(tessera::rendering::rhi::DeviceDesc{});
    CountingRasterizer rec;
    auto s = chart::ChartSurface::make_sankey(*device, rec, config(budget()), "Budget");
    expect(s->sankey() != nullptr && s->polar() == nullptr && s->map() == nullptr,
           "the Sankey raster is reachable");
    const chart::ChartSurfaceUpdate u = s->update();
    expect(u.changed && u.full && u.bytes == 320u * 200u * 4u, "the first update uploads all");
    expect(!s->update().changed, "a static surface uploads nothing");
    const chart::ChartSurfaceAccessibility a = s->accessibility();
    expect(a.role == "img" && a.label == "Budget" && a.value.starts_with("Sankey diagram") &&
               a.data_table.starts_with("Source\tTarget\tValue"),
           "role, name, value text and data table");
    const path::PointF rent = center_of(s->sankey()->layout().nodes[2]);
    expect(s->set_hover_point(rent.x, rent.y) && s->update().changed, "hover reaches the raster");
    expect(s->clear_hover() && s->update().changed, "and clears");
    expect(!s->set_spec(chart::ChartSpec{}), "an options spec is refused");
    expect(s->interaction() == nullptr && s->series_count() == 0,
           "no interaction controller and no series ring");
}

} // namespace

int main() {
    retained();
    validation();
    hover();
    labels();
    animation();
    text_alternative();
    surface();
    return tessera::test::chart_text::g_failures == 0 ? 0 : 1;
}

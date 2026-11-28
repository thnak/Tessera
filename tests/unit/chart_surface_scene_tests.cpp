// SPDX-License-Identifier: MIT
//
// Scene hookup of ChartSurface (issue #1086): quads reach the sink as draw_texture calls (also
// through a damage-clipped sink), accessibility() lands in the accessibility tree, and device loss
// rebuilds every texture. Null device, deterministic column rasterizer.

#include "a11y_test_helpers.hpp"
#include "chart_line_support.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/ui/chart/chart_surface_scene.hpp"
#include "tessera/ui/paint/clipped_paint_sink.hpp"

#include <vector>

namespace {

namespace rhi = tessera::rendering::rhi;
namespace chart = tessera::ui::chart;
using namespace tessera::test::chart_line;
using a11y_test::build;
using a11y_test::child;
using a11y_test::StubStyles;

class RecordingSink final : public tessera::ui::paint::PaintSink {
public:
    void fill_rect(const rhi::Rect&, const rhi::Color&) override {}
    void fill_rounded_rect(const rhi::Rect&, const rhi::Color&, float) override {}
    void draw_texture(const tessera::ui::paint::TextureDraw& draw) override {
        draws.push_back(draw);
    }
    std::vector<tessera::ui::paint::TextureDraw> draws;
};

std::unique_ptr<rhi::Device> null_device() {
    return tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
}

chart::LineChartConfig line_config() {
    chart::LineChartConfig c;
    c.width = 64;
    c.height = 32;
    c.pixels_per_second = 8.0;
    return c;
}

bool paints_quads_into_the_box() {
    auto device = null_device();
    ColumnRasterizer fake;
    auto surface = chart::ChartSurface::make_line(*device, fake, line_config(), 4096, "cpu");
    std::uint64_t index = 0;
    feed(surface->series(), index, 100, 0.0625);
    (void)surface->update();
    RecordingSink sink;
    const std::size_t one = chart::paint_chart_surface(*surface, {10, 20, 128, 64}, sink);
    bool ok = expect(one == 1 && sink.draws.size() == 1, "an unscrolled surface is one quad");
    ok = expect(sink.draws[0].texture == surface->texture(), "the surface texture is drawn") && ok;
    ok = expect(sink.draws[0].rect.x == 10 && sink.draws[0].rect.width == 128 &&
                    sink.draws[0].rect.y == 20 && sink.draws[0].rect.height == 64,
                "the quad fills the box (raster stretched 2x)") &&
         ok;
    // Scroll past the column ring's wrap: two quads that tile the box.
    feed(surface->series(), index, 1000, 0.0625);
    (void)surface->update();
    sink.draws.clear();
    const std::size_t two = chart::paint_chart_surface(*surface, {0, 0, 64, 32}, sink, 0.5f);
    ok = expect(two == 2 && sink.draws.size() == 2, "a scrolled surface is two quads") && ok;
    if (sink.draws.size() == 2) {
        ok = expect(sink.draws[0].rect.x + sink.draws[0].rect.width == sink.draws[1].rect.x &&
                        sink.draws[1].rect.right() == 64,
                    "the two quads abut and cover the box") &&
             expect(sink.draws[0].tint.a == 0.5f, "opacity folds into the tint") && ok;
    }
    sink.draws.clear();
    ok = expect(chart::paint_chart_surface(*surface, {0, 0, 0, 32}, sink) == 0 &&
                    chart::paint_chart_surface(*surface, {0, 0, 64, 32}, sink, 0.0f) == 0 &&
                    sink.draws.empty(),
                "an empty box or zero opacity draws nothing") &&
         ok;
    return ok;
}

bool damage_clip_replays_texture() {
    auto device = null_device();
    ColumnRasterizer fake;
    auto surface = chart::ChartSurface::make_line(*device, fake, line_config(), 4096);
    RecordingSink target;
    const std::vector<rhi::Scissor> inside{{0, 0, 64, 32}};
    const std::vector<rhi::Scissor> outside{{200, 200, 8, 8}};
    {
        tessera::ui::paint::ClippedPaintSink clipped(target, inside);
        (void)chart::paint_chart_surface(*surface, {0, 0, 64, 32}, clipped);
    }
    const bool hit = target.draws.size() == 1;
    {
        tessera::ui::paint::ClippedPaintSink clipped(target, outside);
        (void)chart::paint_chart_surface(*surface, {0, 0, 64, 32}, clipped);
    }
    return expect(hit, "a damage region over the chart replays the texture") &&
           expect(target.draws.size() == 1, "a region elsewhere replays nothing");
}

bool accessibility_reaches_the_tree() {
    auto device = null_device();
    ColumnRasterizer fake;
    auto surface = chart::ChartSurface::make_line(*device, fake, line_config(), 4096, "CPU load");
    std::uint64_t index = 0;
    feed(surface->series(), index, 10, 0.0625);
    tessera::ui::Node root(1);
    root.set_bounds({0, 0, 200, 200});
    tessera::ui::Node& node = child(root, 2);
    node.set_bounds({0, 0, 64, 32});
    chart::ChartAccessibilityBinding binding;
    bool ok = expect(binding.sync(node, *surface), "pairs are stored");
    StubStyles styles;
    tessera::ui::a11y::A11ySnapshot snapshot;
    (void)build(root, styles, snapshot);
    const auto at = tessera::ui::a11y::find_by_node_id(snapshot, 2);
    if (!expect(at != tessera::ui::a11y::kInvalidIndex, "the chart node is in the tree")) {
        return false;
    }
    const auto& entry = snapshot.nodes[at];
    ok = expect(entry.role == tessera::ui::a11y::Role::Image, "role is image") && ok;
    ok = expect(tessera::ui::a11y::name_of(entry) == "CPU load", "label is the name") && ok;
    ok = expect(tessera::ui::a11y::description_of(entry) == surface->accessibility().value,
                "the value text is the description") &&
         ok;
    // Streaming changes the text; a re-sync replaces the pair instead of adding one.
    feed(surface->series(), index, 5, 0.0625);
    const std::size_t pairs = node.aria_attributes().size();
    ok = expect(binding.sync(node, *surface) && node.aria_attributes().size() == pairs,
                "a re-sync replaces the pairs") &&
         ok;
    const auto again = [&] {
        tessera::ui::a11y::A11ySnapshot next;
        StubStyles more;
        (void)build(root, more, next);
        return next;
    }();
    ok = expect(tessera::ui::a11y::description_of(again.nodes[1]) == surface->accessibility().value,
                "the tree follows the latest series text") &&
         ok;
    return ok;
}

bool device_loss_restores_textures() {
    auto device = null_device();
    ColumnRasterizer fake;
    auto a = chart::ChartSurface::make_line(*device, fake, line_config(), 4096);
    auto b = chart::ChartSurface::make_sparkline(*device, fake, chart::SparklineConfig{40, 16}, 64);
    std::uint64_t index = 0;
    feed(a->series(), index, 50, 0.0625);
    (void)a->update();
    auto replacement = null_device();
    std::vector<chart::ChartSurface*> all{a.get(), nullptr, b.get()};
    device.reset();
    bool ok = expect(chart::restore_chart_surfaces(*replacement, all) == 2,
                     "every live surface is recreated");
    const auto after = a->update();
    ok = expect(after.full && !after.failed, "the next update re-uploads every column") && ok;
    ok = expect(a->stats().texture_creations == 2 && b->stats().texture_creations == 2,
                "recreation is counted") &&
         ok;
    return ok;
}

} // namespace

int main() {
    bool ok = paints_quads_into_the_box();
    ok = damage_clip_replays_texture() && ok;
    ok = accessibility_reaches_the_tree() && ok;
    ok = device_loss_restores_textures() && ok;
    return ok ? 0 : 1;
}

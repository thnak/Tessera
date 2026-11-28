// SPDX-License-Identifier: MIT
//
// In-pass chart paint (issue #1112): the ChartSurfaceHost as a NodePaintHook. The chart draws in
// its node's paint slot, so a later sibling covers it; the quads ride in the per-node cache, the
// subtree draw list and a warm replay; a changed series or a replaced texture re-records. Null
// device, deterministic column rasterizer, no GPU.

#include "chart_line_support.hpp"
#include "paint_cache_test_support.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/ui/chart/chart_surface_host.hpp"

#include <string>

namespace {

namespace rhi = tessera::rendering::rhi;
namespace chart = tessera::ui::chart;
using namespace paint_cache_test;
using tessera::test::chart_line::ColumnRasterizer;
using tessera::test::chart_line::feed;
using tessera::ui::has_flag;

// One letter per call: F = fill_rect, T = draw_texture, so the order is the test's subject.
class OrderSink final : public PaintSink {
public:
    void fill_rect(const Rect&, const Color&) override {
        order += 'F';
    }
    void fill_rounded_rect(const Rect&, const Color&, float) override {
        order += 'R';
    }
    void draw_texture(const tessera::ui::paint::TextureDraw&) override {
        order += 'T';
    }
    std::string order;
};

struct Scene {
    std::unique_ptr<rhi::Device> device =
        tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    ColumnRasterizer fake;
    std::unique_ptr<chart::ChartSurface> surface;
    Node root{1};
    Node* chart_node = nullptr;
    Node* cover = nullptr;
    CountingStyles styles;
    chart::ChartSurfaceHost host;
    std::uint64_t index = 0;

    Scene() {
        chart::LineChartConfig config;
        config.width = 64;
        config.height = 32;
        config.pixels_per_second = 8.0;
        surface = chart::ChartSurface::make_line(*device, fake, config, 4096, "CPU");
        root.set_bounds({0, 0, 200, 100});
        chart_node = &root.add_child(std::make_unique<Node>(2));
        chart_node->set_bounds({10, 10, 64, 32});
        // Later sibling covering the chart's right half, in tree order after the chart.
        cover = &root.add_child(std::make_unique<Node>(3));
        cover->set_bounds({40, 10, 64, 32});
        styles.set(1, styled({{"background-color", "#101010"}}));
        styles.set(2, styled({{"background-color", "#202020"}}));
        styles.set(3, styled({{"background-color", "#ff0000"}}));
        host.set_in_pass_paint(true);
        (void)host.attach(*chart_node, *surface);
        feed(surface->series(), index, 100, 0.0625);
        (void)host.tick(0.016);
    }
    void settle() {
        clear_all(root);
    }
};

PaintContext hooked(Scene& s, PaintCache* cache = nullptr,
                    tessera::ui::paint::SubtreePaintCache* subtree = nullptr) {
    PaintContext context;
    context.node_hook = &s.host;
    context.paint_cache = cache;
    context.subtree_cache = subtree;
    return context;
}

std::string paint(Scene& s, const PaintContext& context) {
    OrderSink sink;
    (void)paint_scene(s.root, s.styles, sink, context);
    return sink.order;
}

bool paints_in_the_nodes_slot() {
    Scene s;
    const std::string order = paint(s, hooked(s));
    // root F, chart node F then its texture, then the covering sibling F: the cover is on top.
    bool ok = expect(order == "FFTF", "the chart draws between its own box and later siblings");
    OrderSink overlay;
    s.host.set_in_pass_paint(false);
    ok = expect(s.host.paint(overlay) == 1 && overlay.order == "T",
                "the overlay route still works") &&
         ok;
    s.host.set_in_pass_paint(true);
    OrderSink none;
    ok = expect(s.host.paint(none) == 0, "overlay paint is off while in-pass") && ok;
    return ok;
}

bool cache_replays_the_texture() {
    Scene s;
    PaintCache cache;
    tessera::ui::paint::SubtreePaintCache subtree;
    const PaintContext context = hooked(s, &cache, &subtree);
    const std::string cold = paint(s, context);
    s.settle();
    const std::string warm = paint(s, context);
    bool ok = expect(cold == "FFTF" && warm == cold, "a warm replay keeps the texture in place");
    ok = expect(cache.stats().hits > 0, "the second paint hit the per-node cache") && ok;
    // The series moves: the node is marked dirty by tick(), re-records, and the output stays.
    feed(s.surface->series(), s.index, 8, 0.0625);
    const chart::ChartHostTick tick = s.host.tick(0.016);
    ok = expect(tick.damaged == 1 && has_flag(s.chart_node->dirty(), tessera::ui::Dirty::Paint),
                "a changed series damages the node") &&
         ok;
    ok = expect(paint(s, context) == "FFTF", "the dirty node re-records its quads") && ok;
    return ok;
}

bool restore_marks_nodes_dirty() {
    Scene s;
    PaintCache cache;
    const PaintContext context = hooked(s, &cache);
    (void)paint(s, context);
    s.settle();
    tessera::runtime::DeviceRecoveryUpdate update;
    update.recovered = true;
    s.host.notify_recovery(update);
    auto replacement = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    (void)s.host.tick(0.016, replacement.get());
    return expect(has_flag(s.chart_node->dirty(), tessera::ui::Dirty::Paint),
                  "a restore repaints so no record keeps the replaced texture") &&
           expect(paint(s, context) == "FFTF", "the chart paints after the restore");
}

} // namespace

int main() {
    bool ok = paints_in_the_nodes_slot();
    ok = cache_replays_the_texture() && ok;
    ok = restore_marks_nodes_dirty() && ok;
    return ok ? 0 : 1;
}

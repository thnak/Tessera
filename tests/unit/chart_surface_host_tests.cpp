// SPDX-License-Identifier: MIT
//
// ChartSurfaceHost (issue #1097): per-tick update only when the series changed, node damage,
// throttled accessibility re-sync, overlay paint (full and damage-clipped) and device-loss restore.
// Null device, deterministic column rasterizer.

#include "chart_line_support.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/rendering/redraw_plan.hpp"
#include "tessera/ui/chart/chart_surface_host.hpp"

#include <string>
#include <vector>

namespace {

namespace rhi = tessera::rendering::rhi;
namespace chart = tessera::ui::chart;
using namespace tessera::test::chart_line;
using tessera::ui::Dirty;
using tessera::ui::Node;

class RecordingSink final : public tessera::ui::paint::PaintSink {
public:
    void fill_rect(const rhi::Rect&, const rhi::Color&) override {}
    void fill_rounded_rect(const rhi::Rect&, const rhi::Color&, float) override {}
    void draw_texture(const tessera::ui::paint::TextureDraw& draw) override {
        draws.push_back(draw);
    }
    std::vector<tessera::ui::paint::TextureDraw> draws;
};

chart::LineChartConfig line_config() {
    chart::LineChartConfig c;
    c.width = 64;
    c.height = 32;
    c.pixels_per_second = 8.0;
    return c;
}

struct Fixture {
    std::unique_ptr<rhi::Device> device =
        tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    ColumnRasterizer fake;
    std::unique_ptr<chart::ChartSurface> surface =
        chart::ChartSurface::make_line(*device, fake, line_config(), 4096, "CPU load");
    Node root{1};
    Node* node = nullptr;
    std::uint64_t index = 0;

    Fixture() {
        root.set_bounds({0, 0, 200, 200});
        node = &root.add_child(std::make_unique<Node>(2));
        node->set_bounds({10, 20, 64, 32});
        node->clear_dirty(Dirty::All);
    }
};

bool dirty_paint(const Node& node) {
    return tessera::ui::has_flag(node.dirty(), Dirty::Paint);
}

bool updates_only_when_changed() {
    Fixture f;
    chart::ChartSurfaceHost host;
    bool ok = expect(host.attach(*f.node, *f.surface), "attach succeeds");
    ok = expect(!host.attach(*f.node, *f.surface), "a node attaches once") && ok;
    f.node->clear_dirty(Dirty::All);
    feed(f.surface->series(), f.index, 20, 0.0625);
    chart::ChartHostTick t = host.tick(0.016);
    ok = expect(t.updated == 1 && t.damaged == 1 && t.bytes > 0, "appended samples upload") && ok;
    ok = expect(dirty_paint(*f.node), "the node is marked paint dirty") && ok;
    f.node->clear_dirty(Dirty::All);
    t = host.tick(0.016);
    ok = expect(t.updated == 0 && t.damaged == 0 && !dirty_paint(*f.node),
                "an idle tick uploads nothing and damages nothing") &&
         ok;
    return ok;
}

bool accessibility_is_throttled() {
    Fixture f;
    chart::ChartSurfaceHost host(chart::ChartHostConfig{0.5});
    (void)host.attach(*f.node, *f.surface);
    feed(f.surface->series(), f.index, 10, 0.0625);
    (void)host.tick(0.1); // changed, but 0.1 s < 0.5 s since attach
    bool ok = expect(host.tick(0.1).a11y_synced == 0, "no sync inside the interval");
    feed(f.surface->series(), f.index, 5, 0.0625);
    chart::ChartHostTick t = host.tick(0.4);
    ok = expect(t.a11y_synced == 1, "the interval elapsed: one sync") && ok;
    ok = expect(host.tick(1.0).a11y_synced == 0, "nothing changed: no sync") && ok;
    return ok;
}

bool paint_is_clipped_to_the_plan() {
    Fixture f;
    chart::ChartSurfaceHost host;
    (void)host.attach(*f.node, *f.surface);
    feed(f.surface->series(), f.index, 100, 0.0625);
    (void)host.tick(0.016);
    RecordingSink sink;
    bool ok = expect(host.paint(sink) == 1 && sink.draws.size() == 1, "unclipped: one quad");
    ok = expect(sink.draws[0].rect.x == 10 && sink.draws[0].rect.y == 20,
                "painted at the world box") &&
         ok;
    tessera::rendering::RedrawPlan plan;
    plan.full_redraw = false;
    plan.scissors.push_back(rhi::Scissor{0, 100, 200, 50});
    sink.draws.clear();
    (void)host.paint(sink, &plan);
    ok = expect(sink.draws.empty(), "a partial plan that misses the box draws nothing") && ok;
    plan.scissors.assign(1, rhi::Scissor{0, 0, 40, 40});
    (void)host.paint(sink, &plan);
    ok = expect(sink.draws.size() == 1, "a partial plan that hits the box replays the quad") && ok;
    f.node->set_visible(false);
    sink.draws.clear();
    ok = expect(host.paint(sink) == 0, "an invisible node is skipped") && ok;
    return ok;
}

bool attaches_by_element_id() {
    Fixture f;
    f.node->set_element_id("cpu");
    chart::ChartSurfaceHost host;
    bool ok = expect(!host.attach_by_id(f.root, "", *f.surface) &&
                         !host.attach_by_id(f.root, "gpu", *f.surface),
                     "an empty or unknown id attaches nothing");
    ok = expect(host.attach_by_id(f.root, "cpu", *f.surface) && host.size() == 1,
                "the node with the id is found in the tree") &&
         ok;
    return ok;
}

bool detach_repaints_the_area() {
    Fixture f;
    chart::ChartSurfaceHost host;
    (void)host.attach(*f.node, *f.surface);
    f.node->clear_dirty(Dirty::All);
    host.detach(*f.node);
    RecordingSink sink;
    return expect(host.size() == 0 && dirty_paint(*f.node) && host.paint(sink) == 0,
                  "detach drops the entry and damages the box");
}

bool device_loss_restore_retries() {
    Fixture f;
    chart::ChartSurfaceHost host;
    (void)host.attach(*f.node, *f.surface);
    feed(f.surface->series(), f.index, 50, 0.0625);
    (void)host.tick(0.016);
    tessera::runtime::DeviceRecoveryUpdate update;
    update.recovered = true;
    host.notify_recovery(update);
    bool ok = expect(host.restore_pending(), "recovery is latched");
    auto replacement = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    const chart::ChartHostTick t = host.tick(0.016, replacement.get());
    ok = expect(t.restored == 1 && !host.restore_pending(), "textures are recreated") && ok;
    ok = expect(t.updated == 1 && f.surface->stats().texture_creations == 2,
                "the same tick re-uploads the new texture") &&
         ok;
    ok = expect(host.tick(0.016, replacement.get()).restored == 0, "the latch is cleared") && ok;
    return ok;
}

// A route change destroys the node and builds a new one with the same id: the chart follows it.
bool survives_a_rebuilt_node() {
    Fixture f;
    f.node->set_element_id("cpu");
    chart::ChartSurfaceHost host;
    bool ok = expect(host.attach_by_id(f.root, "cpu", *f.surface), "attach");
    feed(f.surface->series(), f.index, 50, 0.0625);
    (void)host.tick(0.016);
    (void)f.root.remove_child(*f.node); // the returned owner dies here
    RecordingSink sink;
    ok = expect(host.paint(sink) == 0 && host.bound() == 0 && !host.animating(),
                "a destroyed node leaves the chart dormant") &&
         ok;
    ok = expect(host.tick(0.016).damaged == 0 && host.size() == 1, "dormant: no work") && ok;
    Node& next = f.root.add_child(std::make_unique<Node>(2));
    next.set_element_id("cpu");
    next.set_bounds({5, 5, 64, 32});
    next.clear_dirty(Dirty::All);
    const chart::ChartHostTick t = host.tick(0.016);
    ok = expect(t.rebound == 1 && host.bound() == 1 && dirty_paint(next),
                "the chart re-binds to the new node and repaints") &&
         ok;
    ok = expect(next.role() == "img", "accessibility is published on the new node") && ok;
    ok = expect(host.paint(sink) == 1 && sink.draws.back().rect.x == 5, "painted there") && ok;
    ok = expect(host.attach_by_id(f.root, "cpu", *f.surface) && host.size() == 1,
                "attaching again after the re-bind is not a failure") &&
         ok;
    return ok;
}

bool follows_the_box_size() {
    Fixture f;
    chart::ChartSurfaceHost host(chart::ChartHostConfig{0.5, true});
    (void)host.attach(*f.node, *f.surface);
    feed(f.surface->series(), f.index, 100, 0.0625);
    (void)host.tick(0.016, f.device.get());
    f.node->set_bounds({10, 20, 128, 48});
    RecordingSink sink;
    (void)host.paint(sink);
    bool ok = expect(host.animating(), "a painted box of another size asks for a frame");
    chart::ChartHostTick t = host.tick(0.016, f.device.get());
    ok = expect(t.resized == 1 && t.updated == 1 && f.surface->width() == 128 &&
                    f.surface->height() == 48 && !host.animating(),
                "the raster is rebuilt at the box size and redrawn") &&
         ok;
    t = host.tick(0.016, f.device.get());
    ok = expect(t.resized == 0 && t.updated == 0, "a settled chart stays idle") && ok;
    return ok;
}

bool keeps_the_raster_by_default() {
    Fixture f;
    chart::ChartSurfaceHost host;
    (void)host.attach(*f.node, *f.surface);
    f.node->set_bounds({10, 20, 128, 48});
    return expect(host.tick(0.016, f.device.get()).resized == 0 && f.surface->width() == 64,
                  "without follow_box_size the raster is stretched");
}

} // namespace

int main() {
    bool ok = updates_only_when_changed();
    ok = accessibility_is_throttled() && ok;
    ok = paint_is_clipped_to_the_plan() && ok;
    ok = attaches_by_element_id() && ok;
    ok = detach_repaints_the_area() && ok;
    ok = device_loss_restore_retries() && ok;
    ok = survives_a_rebuilt_node() && ok;
    ok = follows_the_box_size() && ok;
    ok = keeps_the_raster_by_default() && ok;
    return ok ? 0 : 1;
}

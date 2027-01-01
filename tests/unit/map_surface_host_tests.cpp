// SPDX-License-Identifier: MIT
//
// MapSurfaceHost: the Map component's surface box gets a texture, is painted, takes drag, wheel
// and keys, idles when settled, and follows a rebuilt node. Null device, procedural tiles.

#include "tessera/rendering/null/null_device.hpp"
#include "tessera/ui/map/land_tiles.hpp"
#include "tessera/ui/map/map_surface_host.hpp"
#include "tessera/ui/map/procedural_tiles.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstdio>
#include <memory>
#include <vector>

namespace {

namespace rhi = tessera::rendering::rhi;
namespace rt = tessera::runtime;
using namespace tessera::ui::map;
using tessera::ui::Dirty;
using tessera::ui::Event;
using tessera::ui::EventType;
using tessera::ui::Node;

int g_failures = 0;
void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

class RecordingSink final : public tessera::ui::paint::PaintSink {
public:
    void fill_rect(const rhi::Rect&, const rhi::Color&) override {}
    void fill_rounded_rect(const rhi::Rect&, const rhi::Color&, float) override {}
    void draw_texture(const tessera::ui::paint::TextureDraw& draw) override {
        draws.push_back(draw);
    }
    std::vector<tessera::ui::paint::TextureDraw> draws;
};

struct Rig {
    std::unique_ptr<rhi::Device> device =
        tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    rt::CompletionQueue ui{128};
    std::unique_ptr<MapView> view;
    Node root{1};
    Node* box = nullptr;
    std::unique_ptr<MapSurfaceHost> host;

    Rig() {
        MapView::Config cfg;
        cfg.viewport.center = {48.8566, 2.3522};
        cfg.viewport.zoom = 5.0;
        cfg.label = "City map";
        view = std::make_unique<MapView>(procedural_source(), procedural_fetcher(), ui, cfg);
        root.set_bounds({0, 0, 800, 600});
        add_box();
        host = std::make_unique<MapSurfaceHost>(*device);
    }
    void add_box() {
        box = &root.add_child(std::make_unique<Node>(2));
        box->set_element_id("map");
        box->set_bounds({10, 20, 360, 240});
    }
    // Ticks until the tiles arrived and the view has nothing left to draw.
    void settle() {
        for (int i = 0; i < 20; ++i) {
            (void)host->tick(0.016);
            ui.run(64);
        }
    }
    void send(EventType type, float x, float y, float dy = 0.0f, std::uint32_t key = 0) {
        Event e;
        e.type = type;
        e.x = x;
        e.y = y;
        e.button = tessera::ui::PointerButton::Left;
        e.scroll_y = dy;
        e.key = key;
        (void)tessera::ui::dispatch_event_to(*box, e);
    }
};

void draws_then_idles() {
    Rig rig;
    expect(!rig.host->attach(rig.root, "nope", *rig.view), "an unknown id attaches nothing");
    expect(rig.host->attach(rig.root, "map", *rig.view), "attach");
    expect(!rig.host->attach(rig.root, "map", *rig.view), "a view attaches once");
    rig.settle();
    expect(rig.view->viewport().width == 360 && rig.view->viewport().height == 240,
           "the view takes the box size");
    expect(!rig.view->accessibility().loading, "tiles loaded");
    expect(!rig.host->animating(), "a settled map is idle");
    rig.box->clear_dirty(Dirty::All);
    const MapHostTick t = rig.host->tick(0.016);
    expect(t.rendered == 0 && !tessera::ui::has_flag(rig.box->dirty(), Dirty::Paint),
           "an idle tick writes and damages nothing");
    RecordingSink sink;
    rig.host->paint_node_content(*rig.box, {10, 20, 360, 240}, 1.0f, sink);
    expect(sink.draws.size() == 1 && sink.draws[0].texture != nullptr &&
               sink.draws[0].texture->extent().width == 360,
           "the box paints the map texture");
    bool labelled = false;
    for (const tessera::ui::AriaAttribute& a : rig.box->aria_attributes()) {
        labelled = labelled || (a.name == "aria-label" && a.value == "City map");
    }
    expect(labelled, "accessibility is published");
}

void input_moves_the_view() {
    Rig rig;
    (void)rig.host->attach(rig.root, "map", *rig.view);
    rig.settle();
    const LatLng before = rig.view->viewport().center;
    rig.send(EventType::PointerDown, 100, 100);
    rig.send(EventType::PointerMove, 200, 100);
    rig.send(EventType::PointerUp, 200, 100);
    expect(rig.view->viewport().center.lng < before.lng, "a drag to the right pans west");
    const double zoom = rig.view->viewport().zoom;
    rig.send(EventType::Wheel, 100, 100, -1.0f);
    rig.settle();
    expect(rig.view->viewport().zoom > zoom, "wheel up zooms in");
    const double zoomed = rig.view->viewport().zoom;
    rig.send(EventType::KeyDown, 0, 0, 0.0f, '-');
    rig.settle();
    expect(rig.view->viewport().zoom < zoomed, "the minus key zooms out");
    expect(!rig.host->animating(), "idle again");
}

void follows_a_rebuilt_node() {
    Rig rig;
    (void)rig.host->attach(rig.root, "map", *rig.view);
    rig.settle();
    (void)rig.root.remove_child(*rig.box);
    expect(!rig.host->animating() && rig.host->tick(0.016).rendered == 0, "dormant");
    rig.add_box();
    const MapHostTick t = rig.host->tick(0.016);
    expect(t.rebound == 1, "re-bound to the new node");
    RecordingSink sink;
    rig.host->paint_node_content(*rig.box, {10, 20, 360, 240}, 1.0f, sink);
    expect(sink.draws.size() == 1, "painted in the new node");
    const double zoom = rig.view->viewport().zoom;
    rig.send(EventType::Wheel, 100, 100, -1.0f);
    rig.settle();
    expect(rig.view->viewport().zoom > zoom, "input works on the new node");
    rig.host->detach(*rig.view);
    expect(rig.host->size() == 0, "detach");
}

// A square of land around Paris on an otherwise empty world.
void land_tiles_fill_the_rings() {
    const std::vector<LandRing> rings{{{40.0, -5.0}, {40.0, 10.0}, {55.0, 10.0}, {55.0, -5.0}}};
    const TileFetcher fetch = land_fetcher(rings);
    TilePixels tile;
    fetch({{0, 0, 0}, "land://0/0/0", 256}, {},
          [&](TileFetchResult r) { tile = std::move(r.pixels); });
    expect(tile.valid_for(256), "a tile of the asked size");
    const auto red = [&](int x, int y) { return tile.rgba[(y * 256 + x) * 4]; };
    expect(red(129, 90) == LandStyle{}.land.r, "inside the ring is land");
    expect(red(20, 90) == LandStyle{}.water.r, "outside is water");
    expect(land_source("Natural Earth").validate().empty(), "the source is usable");
    // A ring across the antimeridian stays two short pieces, not a band round the world.
    const TileFetcher wrapped =
        land_fetcher({{{-20.0, 170.0}, {-20.0, -170.0}, {20.0, -170.0}, {20.0, 170.0}}});
    wrapped({{0, 0, 0}, "land://0/0/0", 256}, {},
            [&](TileFetchResult r) { tile = std::move(r.pixels); });
    expect(red(2, 128) == LandStyle{}.land.r && red(253, 128) == LandStyle{}.land.r &&
               red(128, 128) == LandStyle{}.water.r,
           "the ring wraps");
}

} // namespace

int main() {
    land_tiles_fill_the_rings();
    draws_then_idles();
    input_moves_the_view();
    follows_a_rebuilt_node();
    return g_failures == 0 ? 0 : 1;
}

// SPDX-License-Identifier: MIT

// The tessera-ui `Map` component end to end under `TestApp`: the real `Map.tsx` is compiled by
// `codegen_map_emit`, mounted, and its surface box is filled by `MapSurfaceHost` with a `MapView`
// over app-supplied land rings. Real pointer and wheel input goes through the production router, so
// a drag pans, the wheel zooms, the zoom buttons drawn over the box do not, and a settled map
// asks for nothing. Null device, no network.

#include "MapPage.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/map/land_tiles.hpp"
#include "tessera/ui/map/map_surface_host.hpp"
#include "tessera/ui/scene/node_find.hpp"

#include <fstream>
#include <memory>
#include <sstream>
#include <string_view>

namespace {

namespace ui = tessera::ui;
namespace map = tessera::ui::map;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

// map.css with the tokens it reads, as the library's instrument theme defines them.
tessera::testing::TestApp::Config map_config() {
    std::ifstream in(TESSERA_MAP_CSS, std::ios::binary);
    std::ostringstream css;
    css << ":root { --border-width: 1px; --space-1: 4px; --space-2: 8px; "
           "--control-height-compact: 32px; --radius-sm: 2px; --radius-md: 4px; }\n"
        << in.rdbuf();
    tessera::testing::TestApp::Config config;
    config.stylesheet = css.str();
    return config;
}

class MapApp final : public tessera::testing::TestApp {
public:
    MapApp()
        : TestApp(map_config()) {}
    void build_scene() override {
        mount(page);
    }
    demo::MapPage page;
};

void pointer(MapApp& app, ui::InputEventType type, float x, float y) {
    ui::InputEvent event;
    event.type = type;
    event.x = x;
    event.y = y;
    event.button = ui::PointerButton::Left;
    event.is_primary = true;
    app.send(event);
}

} // namespace

int main() {
    auto device =
        tessera::rendering::null::create_null_device(tessera::rendering::rhi::DeviceDesc{});
    tessera::runtime::CompletionQueue completions{128};
    map::MapView::Config config;
    config.viewport.center = {16.0, 106.0};
    config.viewport.zoom = 3.0;
    config.label = "World map";
    map::MapView view(map::land_source("Made with Natural Earth"),
                      map::land_fetcher({{{8.0, 100.0}, {8.0, 110.0}, {22.0, 106.0}}}), completions,
                      config);

    MapApp app;
    app.build();
    map::MapSurfaceHost host(*device);
    check(host.attach(app.root(), "world-map", view), "the Map frame has the surface box");
    check(app.host().add_tick_host(host), "tick host");
    check(app.host().add_node_paint_hook(host), "paint hook");

    const auto run = [&] {
        for (int i = 0; i < 20; ++i) {
            app.settle_frame();
            completions.run(64);
            app.advance(0.05);
        }
    };
    run();
    check(view.viewport().width == 360 && view.viewport().height == 240,
          "the view has the size map.css gives the box");
    check(!view.accessibility().loading && !host.animating(), "loaded and idle");

    const ui::Node* box = ui::find_node_by_element_id(app.root(), "world-map");
    check(box != nullptr, "surface box");
    const auto bounds = box->world_bounds();
    const float cx = bounds.x + bounds.width / 2;
    const float cy = bounds.y + bounds.height / 2;

    const double lng = view.viewport().center.lng;
    pointer(app, ui::InputEventType::PointerDown, cx, cy);
    pointer(app, ui::InputEventType::PointerMove, cx + 60, cy);
    pointer(app, ui::InputEventType::PointerUp, cx + 60, cy);
    run();
    check(view.viewport().center.lng < lng, "a drag pans the map");

    const double zoom = view.viewport().zoom;
    ui::InputEvent wheel;
    wheel.type = ui::InputEventType::Wheel;
    wheel.x = cx;
    wheel.y = cy;
    wheel.dy = -1.0f;
    app.send(wheel);
    run();
    check(view.viewport().zoom > zoom, "the wheel zooms in");
    check(!host.animating(), "idle after the tween");

    host.detach(view);
    return failures == 0 ? 0 : 1;
}

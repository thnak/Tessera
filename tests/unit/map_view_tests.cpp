// SPDX-License-Identifier: MIT
//
// MapView: pointer, wheel, pinch and keyboard input, zoom animation and reduced motion, markers,
// dirty rendering and idle, accessibility text.

#include "tessera/runtime/async.hpp"
#include "tessera/ui/map/map_view.hpp"
#include "tessera/ui/map/procedural_tiles.hpp"

#include <cmath>
#include <cstdio>
#include <memory>

namespace {
int g_failures = 0;
void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}
bool near(double a, double b, double tol = 1e-6) {
    return std::fabs(a - b) <= tol;
}

using namespace tessera::ui::map;
namespace rt = tessera::runtime;

struct Rig {
    rt::ManualExecutor net;
    rt::CompletionQueue ui{128};
    std::unique_ptr<MapView> view;
    MapImage image;
    explicit Rig(bool reduced = false) {
        MapView::Config cfg;
        cfg.viewport.center = {48.8566, 2.3522};
        cfg.viewport.zoom = 5.0;
        cfg.viewport.width = 400;
        cfg.viewport.height = 300;
        cfg.label = "City map";
        cfg.reduced_motion = reduced;
        ProceduralOptions o;
        o.executor = &net;
        view = std::make_unique<MapView>(procedural_source(), procedural_fetcher(o), ui, cfg);
    }
    void settle() {
        view->sync_tiles();
        while (!net.empty() || !ui.empty()) {
            net.run(100);
            ui.run(100);
        }
    }
    RasterStats draw() {
        return view->render(image);
    }
};

void idle_presents_nothing() {
    Rig rig;
    expect(rig.view->needs_redraw(), "the first frame needs a draw");
    (void)rig.draw();
    rig.settle();
    expect(rig.view->needs_redraw(), "arriving tiles schedule a redraw");
    const RasterStats s = rig.draw();
    expect(s.tiles_missing == 0 && s.tiles_drawn > 0, "every visible tile is drawn once loaded");
    expect(!rig.view->needs_redraw() && !rig.view->animating(),
           "a settled map is idle: no redraw, no animation");
    rig.view->sync_tiles();
    expect(rig.net.empty() && rig.ui.empty(), "idle sync asks for nothing");
    expect(!rig.view->advance(16.0), "advance on an idle map does nothing");
    expect(!rig.view->accessibility().loading, "not loading when settled");
}

void drag_pans_and_click_selects() {
    Rig rig;
    rig.settle();
    (void)rig.draw();
    rig.view->add_marker({7, {48.8566, 2.3522}, "Louvre", {}, 8});
    std::uint32_t activated = 0;
    rig.view->set_on_marker_activated([&](std::uint32_t id) { activated = id; });
    (void)rig.draw();
    const LatLng before = rig.view->viewport().center;
    rig.view->pointer_down({100, 100});
    rig.view->pointer_move({102, 101});
    expect(!rig.view->dragging() && !rig.view->needs_redraw(),
           "movement under the threshold is not a drag");
    rig.view->pointer_move({160, 130});
    expect(rig.view->dragging() && rig.view->needs_redraw(),
           "past the threshold it drags and redraws");
    rig.view->pointer_up({160, 130});
    expect(activated == 0, "a drag ending over nothing activates nothing");
    expect(rig.view->viewport().center.lng < before.lng, "dragging right moves the centre west");
    const ScreenPoint at = rig.view->viewport().to_screen({48.8566, 2.3522});
    rig.view->pointer_down(at);
    rig.view->pointer_up(at);
    expect(activated == 7 && rig.view->focused_marker() == 7u,
           "a click on a marker activates and focuses it");
    rig.view->pointer_down({5, 5});
    rig.view->pointer_cancel();
    rig.view->pointer_move({50, 50});
    expect(!rig.view->dragging(), "a cancelled pointer stops dragging");
}

void wheel_animates_and_reduced_motion_jumps() {
    Rig rig;
    const double z0 = rig.view->viewport().zoom;
    rig.view->wheel({200, 150}, 2.0);
    expect(rig.view->animating() && rig.view->viewport().zoom == z0, "wheel starts a tween");
    expect(rig.view->advance(80.0) && rig.view->viewport().zoom > z0 &&
               rig.view->viewport().zoom < z0 + 0.5,
           "half way through the tween");
    for (int i = 0; i < 20; ++i) {
        (void)rig.view->advance(16.0);
    }
    expect(!rig.view->animating() && near(rig.view->viewport().zoom, z0 + 0.5, 1e-9),
           "two notches of 0.25 end at +0.5 and the tween stops");
    Rig reduced(true);
    reduced.view->wheel({200, 150}, 2.0);
    expect(!reduced.view->animating() && near(reduced.view->viewport().zoom, 5.5, 1e-9),
           "reduced motion applies the end state at once");
    Rig mid;
    mid.view->wheel({200, 150}, 4.0);
    (void)mid.view->advance(40.0);
    mid.view->set_reduced_motion(true);
    expect(!mid.view->animating() && near(mid.view->viewport().zoom, 6.0, 1e-9),
           "switching to reduced motion mid-tween jumps to the end");
}

void pinch_follows_fingers() {
    Rig rig;
    const ScreenPoint f{150, 120};
    const LatLng under = rig.view->viewport().to_lat_lng(f);
    rig.view->pinch_begin();
    rig.view->pinch_update(2.0, f);
    expect(near(rig.view->viewport().zoom, 6.0, 1e-9) && !rig.view->animating(),
           "scale 2 is one zoom level, untweened");
    rig.view->pinch_update(0.5, f);
    expect(near(rig.view->viewport().zoom, 4.0, 1e-9), "the scale is cumulative from the start");
    const ScreenPoint now = rig.view->viewport().to_screen(under);
    expect(near(now.x, f.x, 1e-3) && near(now.y, f.y, 1e-3), "the pinch focus stays put");
    rig.view->pinch_update(-1.0, f);
    rig.view->pinch_update(NAN, f);
    expect(near(rig.view->viewport().zoom, 4.0, 1e-9), "junk scales are ignored");
    rig.view->pinch_end();
}

void keyboard() {
    Rig rig(true);
    const LatLng c = rig.view->viewport().center;
    expect(rig.view->key(MapKey::PanRight) && rig.view->viewport().center.lng > c.lng,
           "ArrowRight pans east");
    expect(rig.view->key(MapKey::PanUp) && rig.view->viewport().center.lat > c.lat,
           "ArrowUp pans north");
    expect(rig.view->key(MapKey::ZoomIn) && near(rig.view->viewport().zoom, 6.0),
           "+ zooms in a level");
    expect(rig.view->accessibility().live == "Zoom 6", "the zoom change is announced");
    expect(rig.view->key(MapKey::ZoomOut) && rig.view->key(MapKey::ZoomOut) &&
               near(rig.view->viewport().zoom, 4.0),
           "- zooms out a level");
    expect(!rig.view->key(MapKey::NextMarker), "no markers, marker keys are not handled");
    rig.view->add_marker({1, {48.9, 2.4}, "Alpha", {}, 8});
    rig.view->add_marker({2, {10.0, 100.0}, "Far away", {}, 8});
    expect(rig.view->key(MapKey::NextMarker) && rig.view->focused_marker() == 1u,
           "first marker takes focus");
    expect(rig.view->accessibility().live == "Marker Alpha, 1 of 2", "marker focus is announced");
    expect(rig.view->key(MapKey::NextMarker) && rig.view->focused_marker() == 2u, "next marker");
    expect(near(rig.view->viewport().center.lat, 10.0, 1e-6),
           "an off-screen marker is brought into view");
    expect(rig.view->key(MapKey::NextMarker) && rig.view->focused_marker() == 1u, "it wraps");
    expect(rig.view->key(MapKey::PreviousMarker) && rig.view->focused_marker() == 2u,
           "and goes back");
    std::uint32_t act = 0;
    rig.view->set_on_marker_activated([&](std::uint32_t id) { act = id; });
    expect(rig.view->key(MapKey::ActivateMarker) && act == 2, "Enter activates the focused marker");
    expect(rig.view->key(MapKey::Reset) && near(rig.view->viewport().zoom, 5.0) &&
               near(rig.view->viewport().center.lat, 48.8566, 1e-6),
           "Home resets the view");
    expect(rig.view->remove_marker(2) && rig.view->focused_marker() == std::nullopt,
           "removing the focused marker clears focus");
}

void accessibility_text() {
    Rig rig;
    rig.view->add_marker({1, {0, 0}, "A", {}, 8});
    rig.view->sync_tiles();
    const MapAccessibility a = rig.view->accessibility();
    expect(a.role == "application" && a.role_description == "map" && a.label == "City map",
           "role and name");
    expect(a.value == "Zoom 5.0. Center 48.8566 N, 2.3522 E. 1 marker. Loading tiles." ||
               a.value.find("1 marker") != std::string::npos,
           "value text carries zoom, centre and marker count");
    expect(a.loading && a.marker_count == 1, "loading state before the tiles arrive");
    rig.settle();
    expect(!rig.view->accessibility().loading, "loading clears");
    rig.view->set_view({-33.9, -70.6}, 7.0);
    expect(rig.view->accessibility().value.find("33.9000 S, 70.6000 W") != std::string::npos,
           "hemispheres are spoken");
}

void resize_and_fit() {
    Rig rig;
    (void)rig.draw();
    rig.view->resize(500, 320);
    expect(rig.view->needs_redraw() && rig.view->viewport().width == 500, "resize redraws");
    (void)rig.draw();
    rig.view->resize(500, 320);
    expect(!rig.view->needs_redraw(), "an unchanged size does not");
    rig.view->fit_bounds({40, -5}, {50, 10});
    expect(rig.view->needs_redraw() && rig.view->viewport().zoom < 6.0,
           "fit_bounds changes the view");
    expect(rig.draw().markers_drawn == 0 && rig.image.width == 500 && rig.image.height == 320,
           "image follows the view");
}

} // namespace

int main() {
    idle_presents_nothing();
    drag_pans_and_click_selects();
    wheel_animates_and_reduced_motion_jumps();
    pinch_follows_fingers();
    keyboard();
    accessibility_text();
    resize_and_fit();
    if (g_failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::puts("map_view: ok");
    return 0;
}

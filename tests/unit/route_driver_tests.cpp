// SPDX-License-Identifier: MIT
//
// The wiring an app no longer writes (issue #1238, navigation-v1.md section 10.1): a host drives
// the `NavController` of its scheduler, pushing the initial route at the first frame and publishing
// every later request at a frame boundary.

#include "tessera/app/host.hpp"
#include "tessera/appfw/navigation_stack.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <string>
#include <utility>
#include <vector>

namespace {

using namespace tessera::appfw;

int failures = 0;

void expect(bool condition, const char* what) {
    if (!condition) {
        tessera::testing::err() << "route_driver: " << what << "\n";
        ++failures;
    }
}

RouteTable make_table() {
    RouteTableConfig config;
    const auto page = [](const char* id, const char* path) {
        return RouteDef{id, path, {}, Presentation::Page, false, DuplicatePolicy::Ignore};
    };
    config.routes = {page("home", "/"), page("a", "/a"), page("b", "/b"), page("lost", "/lost")};
    config.not_found_route = "lost";
    config.initial_route = "home";
    config.max_path_segments = 4;
    config.max_params = 4;
    return std::move(*RouteTable::create(std::move(config)));
}

struct App {
    RouteTable table = make_table();
    tessera::ui::UpdateScheduler scheduler;
    tessera::ui::Node root{1};
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop{clock};
    tessera::app::AppHost host{root, tessera::ui::style::compile_stylesheet(""), loop};

    App() {
        host.set_update_scheduler(&scheduler);
    }
    void frame() {
        (void)host.begin_frame(1.0 / 60.0);
        host.end_frame();
    }
};

std::string active(const NavController& navigation) {
    return navigation.active() == nullptr ? std::string() : navigation.active()->route_id;
}

void first_frame_pushes_the_initial_route() {
    App app;
    NavController navigation(app.table, app.scheduler);
    expect(navigation.depth() == 0, "nothing is pushed before a frame");
    app.frame();
    expect(active(navigation) == "home" && !navigation.pending(), "the first frame publishes home");
    expect(navigation.push("/a").has_value() && navigation.pending(), "a request waits");
    app.frame();
    expect(!navigation.pending() && navigation.route().get().entry.route_id == "a",
           "the next frame publishes it");
}

void a_push_before_the_first_frame_wins() {
    App app;
    NavController navigation(app.table, app.scheduler);
    (void)navigation.push("/b");
    app.frame();
    expect(active(navigation) == "b" && navigation.depth() == 1, "no initial route under it");
}

void an_app_can_keep_the_wiring() {
    App app;
    NavController navigation(app.table, app.scheduler, {.host_driven = false});
    app.frame();
    expect(navigation.depth() == 0, "host_driven = false pushes nothing");
    (void)navigation.push("/a");
    app.frame();
    expect(navigation.pending(), "and publishes nothing");
}

void the_driver_leaves_with_its_controller() {
    App app;
    {
        NavController navigation(app.table, app.scheduler);
        expect(app.scheduler.route_driver().user == &navigation, "registered");
    }
    expect(app.scheduler.route_driver().frame_boundary == nullptr, "cleared");
    app.frame();
}

} // namespace

int main() {
    first_frame_pushes_the_initial_route();
    a_push_before_the_first_frame_wins();
    an_app_can_keep_the_wiring();
    the_driver_leaves_with_its_controller();
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "route_driver: ok\n";
    return 0;
}

// SPDX-License-Identifier: MIT
//
// The navigator sample's shared harness: the route table and controller, the scene that hosts the
// TSX `App`, the window options, and the input and frame helpers the run modes share
// (main.cpp: --windowed and --auto; scripted_runs.cpp: --stress, --live and --hammer).

#pragma once

#include "App.hpp"
#include "tessera/app/window.hpp"
#include "tessera/appfw/navigation_route.hpp"
#include "tessera/appfw/navigation_stack.hpp"
#include "tessera/appfw/router_service.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstdint>
#include <string>

namespace nav_demo {

inline constexpr std::uint32_t kWidth = 420;
inline constexpr std::uint32_t kHeight = 560;

// Set by --validate: the Khronos validation layer with synchronization validation.
inline bool g_validate = false;
// Set by --no-groups: shared elements off, to tell the group path from the root path.
inline bool g_no_groups = false;
// Set by --no-transition: no view-transition host on the router, plain route changes.
inline bool g_no_transition = false;

// The window's route state: one table, one controller and the router service the TSX resolves.
struct Routing {
    explicit Routing(tessera::ui::UpdateScheduler& scheduler);
    static tessera::appfw::RouteTable make_table();

    tessera::appfw::RouteTable table;
    tessera::appfw::NavController controller;
    tessera::appfw::NavRouterService router;
    tessera::appfw::ServiceContext services;
};

struct Scene {
    explicit Scene(tessera::ui::UpdateScheduler& scheduler)
        : routing(scheduler) {
        app.build(root);
        app.attach_scheduler(scheduler);
        app.mount(routing.services);
    }
    tessera::ui::Node root{900};
    Routing routing;
    nav_sample::App app;
};

tessera::ui::style::CompiledStyleSheet sheet();
tessera::app::WindowOptions options(tessera::runtime::Clock* clock, bool visible);
// Attaches the router to the window's view transitions and commits routes at each frame start.
void connect(tessera::app::WindowHost& host, Routing& routing);
// Pumps until one more frame presented (true) or 200 attempts passed (false).
bool pump_present(tessera::app::WindowHost& host);
// Presses the first card's title on the gallery screen: the press bubbles to the card.
void click_first_card(tessera::app::WindowHost& host, tessera::ui::Node& root);
// A click at (x, y) in logical pixels.
void click_at(tessera::app::WindowHost& host, float x, float y);
// The share of pixels that differ between two frames of one size.
double changed_share(const tessera::app::CapturedFrame& left,
                     const tessera::app::CapturedFrame& right);
bool write_png(const std::string& path, const tessera::app::CapturedFrame& frame);

} // namespace nav_demo

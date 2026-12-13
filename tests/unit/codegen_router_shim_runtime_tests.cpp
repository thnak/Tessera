// SPDX-License-Identifier: MIT
//
// The react-router shim from TSX, end to end (issue #1118). `Shell.g.hpp` and `Frame.g.hpp` are
// generated at build time from a file that uses Routes with a nested layout (`/orders`, an index
// route and `:id`), Outlet, NavLink, useLocation and useParams (codegen_router_shim_emit). This
// test mounts the root over a real `NavRouterService` and `NavController` and checks what the shim
// promises: a route shows only the screen of the active pattern, a layout wraps its descendants
// and its Outlet shows the matching child, the location and the param follow the controller at the
// frame boundary, the NavLink is active exactly on its path, and an unmounted tree is silent.

#include "Dual.hpp"
#include "Filters.hpp"
#include "Guard.hpp"
#include "Paged.hpp"
#include "Redirect.hpp"
#include "Shell.hpp"
#include "tessera/appfw/navigation_route.hpp"
#include "tessera/appfw/navigation_stack.hpp"
#include "tessera/appfw/router_service.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace tessera::appfw;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

// Every text of the subtree, in tree order, joined with "|": the visible content of a screen.
void collect(const tessera::ui::Node& node, std::string& out) {
    if (node.paint_data().has_value() && !node.paint_data()->text.empty()) {
        out += (out.empty() ? "" : "|") + node.paint_data()->text;
    }
    for (const auto& child : node.children()) {
        collect(*child, out);
    }
}

std::string texts(const tessera::ui::Node& root) {
    std::string out;
    collect(root, out);
    return out;
}

// The class name of the first node in the subtree that has one.
void find_class(const tessera::ui::Node& node, std::string& out) {
    if (out.empty() && !node.class_name().empty()) {
        out = std::string(node.class_name());
    }
    for (const auto& child : node.children()) {
        find_class(*child, out);
    }
}

std::string nav_class(const tessera::ui::Node& root) {
    std::string out;
    find_class(root, out);
    return out;
}

RouteTable make_table() {
    RouteTableConfig config;
    config.routes.push_back(
        RouteDef{"home", "/", {}, Presentation::Page, false, DuplicatePolicy::Ignore});
    config.routes.push_back(
        RouteDef{"orders", "/orders", {}, Presentation::Page, false, DuplicatePolicy::Ignore});
    config.routes.push_back(
        RouteDef{"plain", "/plain", {}, Presentation::Page, false, DuplicatePolicy::Ignore});
    RouteDef detail;
    detail.id = "orders.detail";
    detail.path = "/orders/:id";
    detail.params = {ParamSpec{"id", ParamType::Int, {}}};
    config.routes.push_back(detail);
    // Issue #1187 item 2: the deep routes' static segments win over `:id` (they are registered
    // first, and the table prefers the more specific pattern).
    config.routes.push_back(RouteDef{
        "orders.deep", "/orders/deep", {}, Presentation::Page, false, DuplicatePolicy::Ignore});
    config.routes.push_back(RouteDef{
        "orders.deeper", "/orders/deeper", {}, Presentation::Page, false, DuplicatePolicy::Ignore});
    config.routes.push_back(RouteDef{
        "not_found", "/not-found", {}, Presentation::Page, false, DuplicatePolicy::Ignore});
    config.not_found_route = "not_found";
    config.initial_route = "home";
    config.max_path_segments = 32;
    config.max_params = 16;
    auto table = RouteTable::create(std::move(config));
    if (!table) {
        tessera::testing::err() << "fixture: the route table is invalid\n";
        std::exit(1);
    }
    return std::move(*table);
}

void click(tessera::ui::Node& target) {
    tessera::ui::Event event;
    event.type = tessera::ui::EventType::Click;
    event.x = 1.0f;
    event.y = 1.0f;
    event.pointer_kind = tessera::ui::PointerKind::Mouse;
    event.button = tessera::ui::PointerButton::Left;
    tessera::ui::dispatch_event_to(target, event);
}

// ADR-116: two blockers on one screen are two keyed holds, so releasing one keeps the other; a
// function condition and a typed, defaulted query run from TSX over the real controller.
void counted_blockers_and_typed_query_checks() {
    tessera::ui::UpdateScheduler scheduler;
    RouteTable table = make_table();
    NavController controller(table, scheduler);
    NavRouterService router(controller, scheduler);
    ServiceContext services;
    check(services.provide<RouterService>(router).has_value(), "the router service is provided");
    check(services.freeze().has_value(), "the registry freezes");
    check(controller.push("/").has_value(), "the route opens");
    (void)controller.commit();

    demo::Dual dual;
    tessera::ui::Node dual_root(910);
    dual.build(dual_root);
    dual.attach_scheduler(scheduler);
    dual.mount(services);
    dual.update();
    tessera::ui::Node& dual_view = *dual_root.children().front();
    check(controller.blocking(), "two dirty conditions block");
    click(*dual_view.children()[1]);
    (void)scheduler.flush();
    dual.update();
    check(controller.blocking(),
          "releasing the first blocker keeps the second one's hold (keyed, not one flag)");
    click(*dual_view.children()[2]);
    (void)scheduler.flush();
    dual.update();
    check(!controller.blocking(), "releasing the last hold unblocks");
    dual.unmount();
    check(!controller.blocking(), "unmounting leaves no hold behind");
    dual.detach_scheduler(scheduler);

    demo::Filters filters;
    tessera::ui::Node filters_root(911);
    filters.build(filters_root);
    filters.attach_scheduler(scheduler);
    filters.mount(services);
    filters.update();
    tessera::ui::Node& filters_view = *filters_root.children().front();
    check(texts(filters_view) == "page=0|q=|closed|none", "absent keys read as their zero values");
    click(*filters_view.children()[4]);
    (void)controller.commit();
    (void)scheduler.flush();
    check(texts(filters_view) == "page=5|q=x y|open|has",
          "one setSearchParams of three typed keys is one call; int, string and bool read back");
    check(controller.active()->query.size() == 3, "all three keys are on the entry");
    router.set_query("page", "abc");
    (void)controller.commit();
    (void)scheduler.flush();
    check(texts(filters_view) == "page=0|q=x y|open|has", "a non-number reads as 0");
    filters.unmount();
    filters.detach_scheduler(scheduler);

    router.set_query("page", "");
    router.set_query("q", "");
    router.set_query("open", "");
    (void)controller.commit();
    demo::Paged paged;
    tessera::ui::Node paged_root(912);
    paged.build(paged_root);
    paged.attach_scheduler(scheduler);
    paged.mount(services);
    paged.update();
    const tessera::ui::Node& paged_view = *paged_root.children().front();
    check(texts(paged_view) == "page=1|name", "an absent key reads its default");
    router.set_query("page", "4");
    router.set_query("sort", "date");
    (void)controller.commit();
    (void)scheduler.flush();
    check(texts(paged_view) == "page=4|date", "a present key overrides the default");
    router.set_query("sort", "");
    (void)controller.commit();
    (void)scheduler.flush();
    check(texts(paged_view) == "page=4|name", "removing the key restores the default");
    paged.unmount();
    paged.detach_scheduler(scheduler);
}

// ADR-105: a `useBlocker` + `useSearchParams` screen and a `<Navigate>`, from TSX, over the real
// controller. The guard is installed by the effect at mount and released by its cleanup.
void guard_and_navigate_checks() {
    tessera::ui::UpdateScheduler scheduler;
    RouteTable table = make_table();
    NavController controller(table, scheduler);
    NavRouterService router(controller, scheduler);
    ServiceContext services;
    check(services.provide<RouterService>(router).has_value(), "the router service is provided");
    check(services.freeze().has_value(), "the registry freezes");
    check(controller.push("/").has_value(), "the route opens");
    (void)controller.commit();

    demo::Guard guard;
    tessera::ui::Node root(901);
    guard.build(root);
    guard.attach_scheduler(scheduler);
    guard.mount(services);
    guard.update();
    const tessera::ui::Node& view = *root.children().front();
    check(controller.blocking(), "mounting a dirty form installs the guard (effect at mount)");
    check(texts(view) == "edit|page=", "nothing held, no query yet");

    router.push("/orders");
    (void)controller.commit();
    (void)scheduler.flush();
    check(controller.active()->route_id == "home", "a push is held while the form is dirty");
    check(texts(view) == "ask|page=", "blocker.state reads blocked at the frame boundary");

    router.set_query("page", "3");
    (void)controller.commit();
    (void)scheduler.flush();
    check(texts(view) == "ask|page=3", "searchParams.get(\"page\") follows the query");

    router.proceed();
    (void)controller.commit();
    (void)scheduler.flush();
    check(controller.active()->route_id == "orders", "proceed applies the held push");
    check(texts(view) == "edit|page=", "the new location has its own (empty) query");

    guard.unmount();
    check(!controller.blocking(), "unmounting the form releases the guard (effect cleanup)");
    guard.detach_scheduler(scheduler);

    demo::Redirect redirect;
    tessera::ui::Node redirect_root(902);
    redirect.build(redirect_root);
    redirect.attach_scheduler(scheduler);
    redirect.mount(services);
    redirect.update();
    check(controller.active()->route_id == "plain" && controller.depth() == 2,
          "<Navigate replace> replaces the active entry when it mounts");
    redirect.unmount();
    redirect.detach_scheduler(scheduler);
}

} // namespace

int main() {
    guard_and_navigate_checks();
    counted_blockers_and_typed_query_checks();
    tessera::ui::UpdateScheduler scheduler;
    RouteTable table = make_table();
    NavController controller(table, scheduler);
    NavRouterService router(controller, scheduler);
    ServiceContext services;
    check(services.provide<RouterService>(router).has_value(), "the router service is provided");
    check(services.freeze().has_value(), "the registry freezes");

    const auto go = [&](std::string_view path) {
        router.push(path);
        (void)controller.commit();
        (void)scheduler.flush();
    };

    demo::Shell shell;
    tessera::ui::Node root(900);
    shell.build(root);
    shell.attach_scheduler(scheduler);
    shell.mount(services);
    shell.update();
    const tessera::ui::Node& view = *root.children().front();
    check(texts(view) == "/|id=|Orders",
          "before the first request the controller has no entry, so no route is switched in");
    check(router.pathname().observer_count() == 2 && router.pattern().observer_count() == 1 &&
              router.param("id").observer_count() == 1,
          "mount subscribed once per read: location and NavLink, pattern, and the id param");

    go("/");
    check(texts(view) == "/|id=|Orders|home", "the root pattern shows only its screen");
    check(nav_class(view) == "tsr-a nav", "the NavLink is inactive off its path");

    go("/orders");
    check(texts(view) == "/orders|id=|Orders|frame|list",
          "the layout wraps its index route, which the Outlet shows");
    check(nav_class(view) == "tsr-a nav active", "the NavLink is active on its path");

    go("/plain");
    check(texts(view) == "/plain|id=|Orders|plain|p-index",
          "a plain layout shows its index route through a bare conditional in the slot");

    go("/orders/42");
    check(texts(view) == "/orders/42|id=42|Orders|frame|ctx=/orders/42",
          "the :id route replaces the index in the same layout, useParams reads 42, and the screen "
          "reads\n          the layout's outlet context");
    check(nav_class(view) == "tsr-a nav active", "the NavLink stays active below its path");

    go("/orders/deep");
    check(texts(view) == "/orders/deep|id=|Orders|frame|wrap|deep=/orders/deep",
          "a consumer below one intermediate reads the layout's outlet context (issue #1187)");
    go("/orders/deeper");
    check(texts(view) == "/orders/deeper|id=|Orders|frame|deep-wrap|wrap|deep=/orders/deeper",
          "a consumer below two intermediates reads the layout's outlet context (issue #1187)");
    go("/");
    check(texts(view) == "/|id=|Orders|home", "leaving the layout removes it and the param clears");

    // Two requests in one frame commit once: the component shows the last route.
    router.push("/orders");
    router.push("/orders/7");
    (void)controller.commit();
    (void)scheduler.flush();
    check(texts(view) == "/orders/7|id=7|Orders|frame|ctx=/orders/7",
          "requests of one frame show the final route");

    shell.unmount();
    check(router.pathname().observer_count() == 0 && router.pattern().observer_count() == 0 &&
              router.param("id").observer_count() == 0,
          "unmount released every subscription");
    go("/orders/9");
    check(texts(view) == "/orders/7|id=7|Orders|frame|ctx=/orders/7",
          "an unmounted tree is not updated");
    shell.detach_scheduler(scheduler);
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen router shim runtime tests passed\n";
    return 0;
}
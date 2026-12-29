// SPDX-License-Identifier: MIT
//
// Late-mounted component trees keep their grandchildren's props (codegen_late_mount_emit,
// codegen_base/late_mount/App.tsx). A component mounted after its owner's first render learns a
// value only at mount (a service read, a mount effect) and hands it down through components that
// are not attached to the scheduler yet. Each case flushes once, as a host does before it paints,
// and reads the text of the leaf, on first mount and on remount, for both host orders: scheduler
// attached before mount (MountedApp) and after it (TestApp::mount).

#include "Branches.hpp"
#include "Fixed.hpp"
#include "PageRows.hpp"
#include "Routed.hpp"
#include "Rows.hpp"
#include "tessera/appfw/navigation_route.hpp"
#include "tessera/appfw/navigation_stack.hpp"
#include "tessera/appfw/router_service.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace tessera::appfw;

int failures = 0;

void collect(const tessera::ui::Node& node, std::string& out) {
    if (node.paint_data().has_value() && !node.paint_data()->text.empty()) {
        out += (out.empty() ? "" : "|") + node.paint_data()->text;
    }
    for (const auto& child : node.children()) {
        collect(*child, out);
    }
}

void expect_texts(const tessera::ui::Node& root, std::string_view expected,
                  std::string_view message) {
    std::string actual;
    collect(root, actual);
    if (actual != expected) {
        tessera::testing::err() << "FAIL: " << message << ": expected \"" << expected
                                << "\", got \"" << actual << "\"\n";
        ++failures;
    }
}

RouteTable make_table() {
    RouteTableConfig config;
    for (const auto& [id, path] : {std::pair{"home", "/"}, std::pair{"page", "/page"},
                                  std::pair{"late", "/late"}, std::pair{"nest", "/nest"},
          std::pair{"not_found", "/nope"}}) {
        config.routes.push_back(
            RouteDef{id, path, {}, Presentation::Page, false, DuplicatePolicy::Ignore});
    }
    config.not_found_route = "not_found";
    config.initial_route = "home";
    config.max_path_segments = 8;
    config.max_params = 4;
    auto table = RouteTable::create(std::move(config));
    if (!table) {
        tessera::testing::err() << "fixture: the route table is invalid\n";
        std::exit(1);
    }
    return std::move(*table);
}

struct App {
    tessera::ui::UpdateScheduler scheduler;
    RouteTable table = make_table();
    NavController controller{table, scheduler};
    NavRouterService router{controller, scheduler};
    ServiceContext services;

    App() {
        if (!services.provide<RouterService>(router).has_value() ||
            !services.freeze().has_value() || !controller.push("/").has_value()) {
            tessera::testing::err() << "fixture: the router service is not provided\n";
            std::exit(1);
        }
        (void)controller.commit();
    }

    void go(std::string_view path) {
        router.push(path);
        (void)controller.commit();
        (void)scheduler.flush();
    }

    template<class Component>
    void mount(Component& component, tessera::ui::Node& root, bool attach_first) {
        component.build(root);
        if (attach_first) {
            component.attach_scheduler(scheduler);
        }
        if constexpr (requires { component.mount(services); }) {
            component.mount(services);
        } else {
            component.mount();
        }
        if (!attach_first) {
            component.attach_scheduler(scheduler);
        }
        component.update();
        (void)scheduler.flush();
    }

    // Nothing is left over: a settled tree runs no further update.
    void expect_idle(std::string_view message) {
        const auto stats = scheduler.flush();
        if (stats.updated != 0 || scheduler.pending()) {
            tessera::testing::err() << "FAIL: " << message << ": the tree did not settle\n";
            ++failures;
        }
    }
};

void fixed_child(bool attach_first) {
    App app;
    demo::Fixed fixed;
    tessera::ui::Node root(910);
    app.mount(fixed, root, attach_first);
    expect_texts(root, "leaf=mounted", "a static child's mount effect reaches its grandchild");
    app.expect_idle("fixed");
    fixed.unmount();
    fixed.detach_scheduler(app.scheduler);
}

void routes(bool attach_first) {
    App app;
    demo::Routed routed;
    tessera::ui::Node root(920);
    app.mount(routed, root, attach_first);
    expect_texts(root, "home", "the start route");
    for (int round = 0; round < 2; ++round) {
        app.go("/page");
        expect_texts(root, "leaf=/page", "a routed page's service read reaches its grandchild");
        app.expect_idle("page route");
        app.go("/late");
        expect_texts(root, "leaf=mounted", "a routed page's mount effect reaches its grandchild");
        app.expect_idle("late route");
        app.go("/nest");
        expect_texts(root, "leaf=mounted|leaf=x",
                     "a late component's own conditional and list reach their grandchildren");
        app.expect_idle("nest route");
        app.go("/");
        expect_texts(root, "home", "leaving the page");
    }
    routed.unmount();
    routed.detach_scheduler(app.scheduler);
}

void conditionals(bool attach_first) {
    App app;
    demo::Branches branches;
    tessera::ui::Node root(930);
    app.mount(branches, root, attach_first);
    for (int round = 0; round < 2; ++round) {
        branches.set_open(true);
        (void)app.scheduler.flush();
        expect_texts(root, "leaf=/|leaf=mounted|leaf=mounted",
                     "conditional and slot branches reach their grandchildren");
        app.expect_idle("open branches");
        branches.set_open(false);
        (void)app.scheduler.flush();
        expect_texts(root, "", "closed branches");
    }
    branches.unmount();
    branches.detach_scheduler(app.scheduler);
}

template<class Component>
void list(bool attach_first, std::string_view value, std::string_view what) {
    App app;
    Component rows;
    tessera::ui::Node root(940);
    app.mount(rows, root, attach_first);
    const std::string one = "leaf=" + std::string(value);
    const std::string two = one + "|" + one;
    rows.set_rows({"a"});
    (void)app.scheduler.flush();
    expect_texts(root, one, what);
    rows.set_rows({"a", "b"});
    (void)app.scheduler.flush();
    expect_texts(root, two, what);
    app.expect_idle(what);
    rows.set_rows({});
    (void)app.scheduler.flush();
    expect_texts(root, "", what);
    rows.set_rows({"b", "c"});
    (void)app.scheduler.flush();
    expect_texts(root, two, what);
    app.expect_idle(what);
    rows.unmount();
    rows.detach_scheduler(app.scheduler);

    // Rows that exist before the list is mounted.
    Component early;
    tessera::ui::Node early_root(950);
    early.set_rows({"a", "b"});
    app.mount(early, early_root, attach_first);
    expect_texts(early_root, two, what);
    app.expect_idle(what);
    early.unmount();
    early.detach_scheduler(app.scheduler);
}

} // namespace

int main() {
    for (const bool attach_first : {true, false}) {
        fixed_child(attach_first);
        routes(attach_first);
        conditionals(attach_first);
        list<demo::Rows>(attach_first, "mounted", "list items with a mount effect");
        list<demo::PageRows>(attach_first, "/", "list items with a service read");
        if (failures != 0) {
            tessera::testing::err() << "(order: attach " << (attach_first ? "before" : "after")
                                    << " mount)\n";
            break;
        }
    }
    return failures == 0 ? 0 : 1;
}

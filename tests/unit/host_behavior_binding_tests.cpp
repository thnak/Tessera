// SPDX-License-Identifier: MIT
//
// `HostBehaviorBinding` supplies the host services of a window (#1527, ADR-110): the layout read
// model and a window title sink go to the router the component attaches through, the post-layout
// hook ticks the behaviors after the frame's layout, and teardown clears all of it. A host without
// those capabilities (the Wasm driver) still binds, and the services stay null.

#include "tessera/app/behavior_binding.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/accessibility/announcement_queue.hpp"
#include "tessera/ui/behavior/host_services.hpp"
#include "tessera/ui/layout/layout_read_model.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"

#include <cmath>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

// The slice of `WindowHost` the binding uses, with the layout and title capabilities.
struct FullHost {
    using InputHook = void (*)(void*, ui::InputRouter&, std::span<const ui::BindingId>);
    ui::InputRouter& input_router() {
        return router;
    }
    void set_input_hook(InputHook, void*) {}
    void set_frame_tick_hook(void (*hook)(void*, double), void* user) {
        tick = {hook, user};
    }
    using DeadlineHook = double (*)(void*);
    void set_behavior_deadline_hook(DeadlineHook hook, void* user) {
        deadline = {hook, user};
    }
    const ui::layout::LayoutReadModel& layout_read_model() const {
        return model;
    }
    ui::accessibility::AnnouncementQueue& announcements() {
        return queue;
    }
    std::string title() const {
        return title_;
    }
    void set_title(std::string_view text) {
        title_.assign(text);
    }
    void set_post_layout_hook(void (*hook)(void*), void* user) {
        post = {hook, user};
    }

    ui::InputRouter router;
    ui::accessibility::AnnouncementQueue queue;
    ui::layout::LayoutReadModel model;
    std::string title_ = "App";
    std::pair<void (*)(void*, double), void*> tick{};
    std::pair<DeadlineHook, void*> deadline{};
    std::pair<void (*)(void*), void*> post{};
};

// What the Wasm driver offers: no layout model, no title, no post-layout hook.
struct BareHost {
    using InputHook = void (*)(void*, ui::InputRouter&, std::span<const ui::BindingId>);
    ui::InputRouter& input_router() {
        return router;
    }
    void set_input_hook(InputHook, void*) {}
    void set_frame_tick_hook(void (*)(void*, double), void*) {}
    ui::InputRouter router;
};

// A component with the seam: it records what the generated attach would hand its behaviors.
struct Probe {
    void attach_behaviors(ui::InputRouter& router) {
        services = ui::behavior::make_services(router);
        attached = true;
        router_seen = services.router == &router;
    }
    void detach_behaviors() {
        attached = false;
    }
    void tick_behaviors(double now_s) {
        ++ticks;
        last_now = now_s;
    }
    ui::behavior::Services services;
    bool attached = false;
    bool router_seen = false;
    int ticks = 0;
    double last_now = -1.0;
};

void test_full_host_services() {
    FullHost host;
    Probe probe;
    {
        tessera::app::HostBehaviorBinding<Probe, FullHost> binding(host, probe);
        check(probe.attached && probe.router_seen, "the component attached through the router");
        check(probe.services.layout == &host.model, "the layout read model reached the behavior");
        check(probe.services.window_title != nullptr, "a title sink reached the behavior");
        check(probe.services.announcements == &host.queue,
              "the host's announcement queue reached the behavior");
        probe.services.window_title->set_title("Sent");
        check(host.title_ == "Sent" && probe.services.window_title->title() == "Sent",
              "the sink reads and writes the host title");
        check(probe.services.deadline.request != nullptr,
              "a behavior deadline sink reached the router");
        check(probe.services.menu_aim != nullptr, "a sibling aim arbiter reached the router");
        check(host.deadline.first != nullptr, "the host registered its deadline query");
        if (host.deadline.first != nullptr) {
            check(!std::isfinite(host.deadline.first(host.deadline.second)),
                  "no behavior deadline is armed before a request");
            probe.services.deadline.request_deadline(&probe, 2.5);
            check(host.deadline.first(host.deadline.second) == 2.5,
                  "the host queries the earliest behavior wake instant");
            probe.services.deadline.request_deadline(&probe,
                                                     std::numeric_limits<double>::infinity());
            check(!std::isfinite(host.deadline.first(host.deadline.second)),
                  "an infinite request disarms the deadline");
        }

        host.tick.first(host.tick.second, 1.5);
        host.post.first(host.post.second);
        check(probe.ticks == 2 && probe.last_now == 1.5,
              "the frame tick and the post-layout hook both tick, with the frame's clock");
    }
    check(!probe.attached, "destroying the binding detaches");
    check(host.router.host_services() == nullptr, "and clears the router's host services");
    check(host.post.first == nullptr, "and clears the post-layout hook");
    check(host.deadline.first == nullptr, "and clears the behavior deadline hook");
}

void test_bare_host_leaves_services_null() {
    BareHost host;
    Probe probe;
    tessera::app::HostBehaviorBinding<Probe, BareHost> binding(host, probe);
    check(probe.attached, "a host without the capabilities still binds");
    check(probe.services.layout == nullptr, "no layout model is supplied");
    check(probe.services.window_title == nullptr, "no title sink is supplied");
    check(probe.services.announcements == nullptr, "no announcement queue is supplied");
}

} // namespace

int main() {
    test_full_host_services();
    test_bare_host_leaves_services_null();
    return failures == 0 ? 0 : 1;
}

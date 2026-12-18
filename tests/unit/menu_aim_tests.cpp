// SPDX-License-Identifier: MIT
//
// `menu_aim` (issue #1890, docs/specs/use-menu-aim-v1.md): the hover-intent behavior driven
// headlessly through the real InputRouter and a deterministic runtime clock. Proves the triangle
// hold, the immediate switch outside it, the panel containment, sibling suppression through the
// MenuAimArbiter, the idle threshold and its wake-deadline request, and detach.

#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/behavior/menu_aim.hpp"
#include "tessera/ui/behavior/menu_aim_arbiter.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <string>

namespace {

using tessera::runtime::ManualClock;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputRouter;
using tessera::ui::Node;
using tessera::ui::behavior::ArgsView;
using tessera::ui::behavior::ArgValue;
using tessera::ui::behavior::MenuAim;
using tessera::ui::behavior::MenuAimArbiter;
using tessera::ui::behavior::OutputValue;
using tessera::ui::behavior::Services;
using tessera::ui::behavior::Targets;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "menu_aim: " << message << "\n";
    }
    return condition;
}

struct Sink {
    double last = std::numeric_limits<double>::infinity();
    int requests = 0;

    static void request(void* context, const void*, double at_s) {
        auto* self = static_cast<Sink*>(context);
        self->last = at_s;
        ++self->requests;
    }
};

// A menu list with two rows and a submenu panel to the right of row A:
//   root (0,0,400,300) -> list (0,0,200,220) -> itemA (10,40,140,30), itemB (10,90,140,30)
//   root -> panel (160,20,120,100)
// Apex (80,55) on itemA opens the triangle to the panel's near left corners (160,20)/(160,120).
// (140,95) lies over itemB and inside the triangle; (120,112) lies over itemB and outside it.
struct Scene {
    Node root{1};
    Node* list = nullptr;
    Node* itemA = nullptr;
    Node* itemB = nullptr;
    Node* panel = nullptr;
    InputRouter router;
    ManualClock clock;
    MenuAimArbiter arbiter;
    Sink sink;
    double last_stamp = 0.0;

    Scene() {
        root.set_bounds({0, 0, 400, 300});
        auto list_node = std::make_unique<Node>(2);
        list_node->set_bounds({0, 0, 200, 220});
        list = &root.add_child(std::move(list_node));
        auto a = std::make_unique<Node>(3);
        a->set_bounds({10, 40, 140, 30});
        itemA = &list->add_child(std::move(a));
        auto b = std::make_unique<Node>(4);
        b->set_bounds({10, 90, 140, 30});
        itemB = &list->add_child(std::move(b));
        auto p = std::make_unique<Node>(5);
        p->set_bounds({160, 20, 120, 100});
        panel = &root.add_child(std::move(p));
    }

    Services services() {
        Services services;
        services.router = &router;
        services.menu_aim = &arbiter;
        services.deadline = {&Sink::request, &sink};
        services.now_s = last_stamp;
        return services;
    }

    void move(float x, float y, double advance = 0.0) {
        if (advance > 0.0) {
            clock.advance(advance);
        }
        last_stamp = clock.now_seconds();
        InputEvent event;
        event.type = InputEventType::PointerMove;
        event.x = x;
        event.y = y;
        event.timestamp_s = last_stamp;
        router.dispatch(root, event);
    }
};

ArgValue bool_arg(bool value) {
    ArgValue arg;
    arg.kind = ArgValue::Kind::Bool;
    arg.boolean = value;
    return arg;
}

ArgValue number_arg(double value) {
    ArgValue arg;
    arg.kind = ArgValue::Kind::Number;
    arg.number = value;
    return arg;
}

struct Outputs {
    bool hovered = false;
    bool aiming = false;
    bool leaving = false;
    bool idle = false;
    bool blocked = false;
};

Outputs read(const MenuAim& behavior) {
    const std::span<const OutputValue> values = behavior.outputs();
    Outputs out;
    if (values.size() >= 5) {
        out.hovered = values[0].boolean;
        out.aiming = values[1].boolean;
        out.leaving = values[2].boolean;
        out.idle = values[3].boolean;
        out.blocked = values[4].boolean;
    }
    return out;
}

bool test_defaults_before_attach() {
    MenuAim behavior;
    const Outputs out = read(behavior);
    return expect(!out.hovered && !out.aiming && !out.leaving && !out.idle && !out.blocked,
                  "every output defaults to false before attach") &&
           expect(behavior.anchor() == nullptr && behavior.panel() == nullptr,
                  "an unattached behavior has no targets");
}

bool test_targets_and_forward_refs() {
    Scene scene;
    MenuAim behavior;
    std::array<Node*, 2> nodes{scene.itemA, scene.panel};
    std::array<ArgValue, 2> args{bool_arg(true), number_arg(150.0)};
    const Services services = scene.services();
    behavior.attach(Targets{nodes}, services, ArgsView{args});
    bool ok = expect(behavior.anchor() == scene.itemA && behavior.panel() == scene.panel,
                     "attach records both target nodes");
    ok = expect(behavior.idle_ms() == 150.0, "idleMs is read from the options") && ok;
    MenuAim refused;
    std::array<Node*, 2> partial{scene.itemA, nullptr};
    refused.attach(Targets{partial}, services, ArgsView{args});
    ok = expect(refused.panel() == nullptr, "a target that holds no node attaches nothing") && ok;
    MenuAim no_service;
    no_service.attach(Targets{nodes}, Services{}, ArgsView{args});
    no_service.update(ArgsView{args});
    no_service.tick(1.0);
    ok = expect(!read(no_service).aiming, "a build with no router reports defaults") && ok;
    return ok;
}

bool test_triangle_hold_and_leave() {
    Scene scene;
    MenuAim behavior;
    std::array<Node*, 2> nodes{scene.itemA, scene.panel};
    std::array<ArgValue, 2> args{bool_arg(true), number_arg(150.0)};
    behavior.attach(Targets{nodes}, scene.services(), ArgsView{args});

    scene.move(80, 55, 1.0); // over row A: opens the submenu
    behavior.update(ArgsView{args});
    Outputs out = read(behavior);
    bool ok = expect(out.hovered && out.aiming && !out.leaving,
                     "the pointer on the anchor is aiming and not leaving");

    scene.move(140, 95, 0.05); // diagonal into row B, inside the triangle
    behavior.update(ArgsView{args});
    out = read(behavior);
    ok = expect(out.aiming && !out.leaving && !out.hovered,
                "a pointer inside the triangle keeps the panel aimed even over a sibling") &&
         ok;

    scene.move(220, 70, 0.05); // over the submenu panel
    behavior.update(ArgsView{args});
    out = read(behavior);
    ok = expect(out.aiming && !out.leaving, "the pointer on the panel keeps it open") && ok;

    scene.move(120, 112, 0.05); // back over row B, below the triangle
    behavior.update(ArgsView{args});
    out = read(behavior);
    ok = expect(!out.aiming && out.leaving && !out.hovered,
                "leaving the triangle switches immediately with no fixed delay") &&
         ok;

    scene.move(80, 55, 0.05); // back on the anchor: the cone re-roots there
    behavior.update(ArgsView{args});
    out = read(behavior);
    ok = expect(out.aiming && !out.leaving, "returning to the anchor re-centres the aim") && ok;
    return ok;
}

bool test_inactive_tracks_hover_only() {
    Scene scene;
    MenuAim behavior;
    std::array<Node*, 2> nodes{scene.itemA, scene.panel};
    std::array<ArgValue, 2> args{bool_arg(false), number_arg(150.0)};
    behavior.attach(Targets{nodes}, scene.services(), ArgsView{args});
    scene.move(80, 55, 1.0);
    behavior.update(ArgsView{args});
    Outputs out = read(behavior);
    bool ok = expect(out.hovered && !out.aiming && !out.leaving && !out.idle,
                     "an inactive panel reports only anchor hover");
    // Activating after the hover remembers the pointer sample as the apex.
    std::array<ArgValue, 2> on{bool_arg(true), number_arg(150.0)};
    behavior.update(ArgsView{on});
    out = read(behavior);
    ok = expect(out.aiming && !out.leaving, "activation on the anchor aims immediately") && ok;
    scene.move(140, 95, 0.05);
    behavior.update(ArgsView{on});
    ok = expect(read(behavior).aiming, "the activation sample is the triangle apex") && ok;
    // Turning the option off resets every aim output.
    behavior.update(ArgsView{args});
    out = read(behavior);
    ok =
        expect(!out.aiming && !out.leaving && !out.idle, "deactivating clears the aim state") && ok;
    return ok;
}

bool test_keyboard_open_with_pointer_elsewhere_leaves() {
    Scene scene;
    MenuAim behavior;
    std::array<Node*, 2> nodes{scene.itemA, scene.panel};
    std::array<ArgValue, 2> args{bool_arg(true), number_arg(150.0)};
    scene.move(300, 250, 1.0); // pointer far from both anchor and panel
    behavior.attach(Targets{nodes}, scene.services(), ArgsView{args});
    const Outputs out = read(behavior);
    return expect(!out.aiming && out.leaving,
                  "a panel opened away from the pointer reports leaving rather than aiming");
}

bool test_panel_and_anchor_hovered_without_pointer_sample() {
    Scene scene;
    MenuAim behavior;
    std::array<Node*, 2> nodes{scene.itemA, scene.panel};
    std::array<ArgValue, 2> args{bool_arg(true), number_arg(150.0)};
    behavior.attach(Targets{nodes}, scene.services(), ArgsView{args});
    Outputs out = read(behavior);
    bool ok = expect(!out.aiming && !out.leaving, "no pointer sample never forces a leave");
    behavior.tick(2.0);
    ok = expect(!read(behavior).idle, "no pointer sample never idles") && ok;
    return ok;
}

bool test_sibling_blocked_inside_triangle() {
    Scene scene;
    MenuAim a;
    MenuAim b;
    std::array<Node*, 2> a_nodes{scene.itemA, scene.panel};
    std::array<Node*, 2> b_nodes{scene.itemB, scene.panel};
    std::array<ArgValue, 2> active{bool_arg(true), number_arg(150.0)};
    std::array<ArgValue, 2> idle{bool_arg(false), number_arg(150.0)};
    const Services services = scene.services();
    a.attach(Targets{a_nodes}, services, ArgsView{active});
    b.attach(Targets{b_nodes}, services, ArgsView{idle});
    scene.move(80, 55, 1.0);
    a.update(ArgsView{active});
    b.update(ArgsView{idle});
    scene.move(140, 95, 0.05); // over itemB, inside itemA's triangle
    a.update(ArgsView{active});
    b.update(ArgsView{idle});
    Outputs a_out = read(a);
    Outputs b_out = read(b);
    bool ok = expect(a_out.aiming && b_out.hovered && b_out.blocked,
                     "a sibling inside the open panel's triangle is blocked");
    scene.move(120, 112, 0.05); // over itemB, outside the triangle
    a.update(ArgsView{active});
    b.update(ArgsView{idle});
    a_out = read(a);
    b_out = read(b);
    ok = expect(a_out.leaving && b_out.hovered && !b_out.blocked,
                "a sibling outside the triangle is not blocked and the aim leaves") &&
         ok;
    // Detaching A removes its entry: B is no longer blocked even inside where the cone was.
    a.detach();
    scene.move(140, 95, 0.05);
    b.update(ArgsView{idle});
    ok = expect(!read(b).blocked, "a detached sibling leaves no blocking entry behind") && ok;
    return ok;
}

bool test_idle_threshold_and_deadline() {
    Scene scene;
    MenuAim behavior;
    std::array<Node*, 2> nodes{scene.itemA, scene.panel};
    std::array<ArgValue, 2> args{bool_arg(true), number_arg(150.0)};
    behavior.attach(Targets{nodes}, scene.services(), ArgsView{args});
    scene.move(80, 55, 5.0);
    behavior.update(ArgsView{args});
    scene.move(140, 95, 0.1); // 5.1s: inside the triangle on itemB
    behavior.update(ArgsView{args});
    bool ok = expect(!read(behavior).idle, "the pointer has not idled yet at the sample instant");
    ok = expect(std::fabs(behavior.next_deadline_s() - 5.25) < 1e-9,
                "the idle threshold arms a wake deadline 150 ms after the sample") &&
         ok;
    ok = expect(std::fabs(scene.sink.last - 5.25) < 1e-9,
                "the deadline sink received the absolute wake instant") &&
         ok;
    behavior.tick(5.20);
    ok = expect(!read(behavior).idle, "the idle threshold has not expired at 5.20s") && ok;
    behavior.tick(5.25);
    ok = expect(read(behavior).idle, "the pointer idle inside the triangle activates at 150 ms") &&
         ok;
    ok = expect(!std::isfinite(behavior.next_deadline_s()) && !std::isfinite(scene.sink.last),
                "reaching the threshold clears the wake deadline") &&
         ok;
    // A new sample resets the idle clock and re-arms the deadline.
    scene.move(138, 95, 0.25); // 5.35s
    behavior.update(ArgsView{args});
    ok = expect(!read(behavior).idle, "moving the pointer clears the idle output") && ok;
    ok = expect(std::fabs(behavior.next_deadline_s() - 5.5) < 1e-9,
                "moving re-arms the idle deadline from the new sample") &&
         ok;
    // Leaving the triangle clears idle and disarms the deadline.
    scene.move(120, 112, 0.05);
    behavior.update(ArgsView{args});
    ok = expect(!read(behavior).idle && read(behavior).leaving, "leaving clears idle") && ok;
    ok = expect(!std::isfinite(behavior.next_deadline_s()),
                "leaving the triangle disarms the idle deadline") &&
         ok;
    // Ticking without a new sample keeps the reached idle state.
    scene.move(140, 95, 0.05);
    behavior.update(ArgsView{args});
    behavior.tick(7.0);
    ok = expect(read(behavior).idle, "idle fires again after re-entering the triangle") && ok;
    behavior.tick(7.0);
    ok = expect(read(behavior).idle, "a repeated tick keeps the reached idle state") && ok;
    return ok;
}

bool test_detach_resets_and_clears_deadline() {
    Scene scene;
    MenuAim behavior;
    std::array<Node*, 2> nodes{scene.itemA, scene.panel};
    std::array<ArgValue, 2> args{bool_arg(true), number_arg(150.0)};
    behavior.attach(Targets{nodes}, scene.services(), ArgsView{args});
    scene.move(80, 55, 1.0);
    behavior.update(ArgsView{args});
    scene.move(140, 95, 0.1);
    behavior.update(ArgsView{args});
    bool ok = expect(std::isfinite(behavior.next_deadline_s()), "a deadline is armed while idle");
    behavior.detach();
    const Outputs out = read(behavior);
    ok = expect(!out.hovered && !out.aiming && !out.leaving && !out.idle && !out.blocked,
                "detach resets every output") &&
         ok;
    ok = expect(!std::isfinite(behavior.next_deadline_s()) && !std::isfinite(scene.sink.last),
                "detach clears the wake deadline") &&
         ok;
    behavior.detach();
    ok = expect(behavior.outputs().size() == 5, "a second detach is a no-op") && ok;
    return ok;
}

} // namespace

int main() {
    bool ok = test_defaults_before_attach();
    ok = test_targets_and_forward_refs() && ok;
    ok = test_triangle_hold_and_leave() && ok;
    ok = test_inactive_tracks_hover_only() && ok;
    ok = test_keyboard_open_with_pointer_elsewhere_leaves() && ok;
    ok = test_panel_and_anchor_hovered_without_pointer_sample() && ok;
    ok = test_sibling_blocked_inside_triangle() && ok;
    ok = test_idle_threshold_and_deadline() && ok;
    ok = test_detach_resets_and_clears_deadline() && ok;
    if (!ok) {
        tessera::testing::err() << "menu_aim: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "menu_aim: ok\n";
    return 0;
}

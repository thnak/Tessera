// SPDX-License-Identifier: MIT
//
// Host view-transition pipeline (ADR-139, element-transitions-v1, issue #1811): AppHost's split
// begin_update/commit_update lifecycle around style/layout, shared-element metadata capture
// through the real style provider, host hooks, presence suppression consumption, the live scene
// staying on the new UI at its final rects while composing, and the NavController bridge.

#include "tessera/app/host.hpp"
#include "tessera/app/navigation_transition.hpp"
#include "tessera/appfw/navigation_stack.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/view_transition.hpp"
#include "tessera/ui/automation/scene_snapshot.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace {

using tessera::app::AppHost;
using tessera::app::HostConfig;
using tessera::app::NavViewTransitionBridge;
using tessera::appfw::NavController;
using tessera::appfw::NavControllerConfig;
using tessera::appfw::NavEntry;
using tessera::appfw::NavTransitionKind;
using tessera::appfw::RouteDef;
using tessera::appfw::RouteTable;
using tessera::appfw::RouteTableConfig;
using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;
using tessera::ui::Dirty;
using tessera::ui::Node;
using tessera::ui::animation::ViewTransitionState;
using tessera::ui::style::compile_stylesheet;

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_host_view_transition: " << message << "\n";
        ++failures;
    }
}

bool near(float lhs, float rhs, float eps = 0.75f) {
    return std::fabs(lhs - rhs) <= eps;
}

struct HookRecord {
    int old_calls = 0;
    int new_calls = 0;
    float old_left = 0.0f;
    float new_left = 0.0f;
    bool update_ran = false;
    bool suppress_style_in_update = false;
    bool suppress_presence_observed = false;
    Node* card = nullptr;

    static void old_hook(void* context) {
        auto* self = static_cast<HookRecord*>(context);
        ++self->old_calls;
        self->old_left = self->card->bounds().x;
    }
    static void new_hook(void* context) {
        auto* self = static_cast<HookRecord*>(context);
        ++self->new_calls;
        self->new_left = self->card->bounds().x;
    }
};

HostConfig config_for() {
    HostConfig config;
    config.width = 200.0f;
    config.height = 100.0f;
    config.view_transition_max_shared_elements = 8;
    return config;
}

void test_host_capture_update_and_live_scene() {
    Node root(1);
    root.set_inline_style_text("background-color", "#101820");
    auto card_ptr = std::make_unique<Node>(2);
    Node& card = root.add_child(std::move(card_ptr));
    card.set_element_kind("View");
    card.set_class_name("card");
    card.set_inline_style_text("view-transition-name", "card");

    auto sheet = compile_stylesheet(R"(
.card { position: absolute; left: 10px; top: 10px; width: 40px; height: 30px;
        background-color: #c83030; }
)");
    ManualClock clock;
    RuntimeLoop loop(clock);
    AppHost host(root, std::move(sheet), loop, config_for());
    (void)host.begin_frame(0.0);

    HookRecord hooks;
    hooks.card = &card;
    host.view_transitions().set_hooks(tessera::ui::animation::ViewTransitionHooks{
        &hooks, &HookRecord::old_hook, &HookRecord::new_hook});

    tessera::ui::animation::ViewTransitionSpec spec;
    spec.duration_ms = 1000.0f;
    spec.easing = tessera::ui::animation::Easing{};
    auto handle = host.start_view_transition(
        [&]() {
            hooks.update_ran = true;
            hooks.suppress_style_in_update = host.view_transitions().suppress_style_transitions();
            card.set_inline_style_text("left", "60px");
            card.set_inline_style_text("top", "40px");
            card.set_inline_style_text("background-color", "#3060c0");
            card.mark_dirty(Dirty::Style | Dirty::Layout | Dirty::Paint | Dirty::Render);
        },
        spec);

    check(host.view_transitions().needs_tick(), "start queues a pending transition");

    const tessera::app::HostFrame frame = host.begin_frame(0.0);
    host.end_frame();
    check(hooks.update_ran, "the update callback ran in the first begin_frame");
    check(hooks.suppress_style_in_update, "the update runs with style transitions suppressed");
    check(hooks.old_calls == 1 && hooks.new_calls == 1,
          "old capture runs before the update and new capture after layout");
    check(near(hooks.old_left, 10.0f), "old capture sees the old geometry");
    check(near(hooks.new_left, 60.0f), "new capture sees the updated geometry");
    check(host.view_transitions().state() == ViewTransitionState::Composing,
          "the host enters Composing after the frame");
    check(host.view_transitions().transition_counter() == 1, "the transition counter advanced");
    const auto& plan = host.view_transitions().shared_plan();
    check(plan.groups.size() == 1 && plan.paired == 1, "the named card paired across the update");
    if (plan.groups.size() == 1) {
        const auto& group = plan.groups.front();
        check(group.name == "card", "the paired group carries the node's name");
        check(near(group.old_capture.rect.x, 10.0f) && near(group.new_capture.rect.x, 60.0f),
              "pairing keeps the old and new rects");
    }
    check(frame.render.full_redraw, "a composing frame forces a full redraw");
    check(handle.ready.resolved(), "ready resolves once composing begins");

    // The live scene (what input, automation and accessibility read) is the new UI at its final
    // rects; only the composited snapshot moves.
    const auto bounds = card.world_bounds();
    check(near(bounds.x, 60.0f) && near(bounds.y, 40.0f), "live scene stays at the final rect");
    check(card.hit_test(70.0f, 50.0f), "input hit-tests the new rect while composing");
    check(!card.hit_test(15.0f, 15.0f), "the old rect is not hittable while composing");
    const auto snapshot = tessera::ui::automation::snapshot_scene(root);
    check(snapshot.has_value(), "automation snapshot succeeds while composing");
    if (snapshot.has_value()) {
        bool found = false;
        for (const auto& node : snapshot->nodes) {
            if (node.bounds.x >= 59.0 && node.bounds.x <= 61.0 && node.bounds.y >= 39.0 &&
                node.bounds.y <= 41.0) {
                found = true;
            }
        }
        check(found, "automation reads the new rect through the live scene");
    }

    // Advance to 25 ms; still composing (no finish yet) and the scene is unchanged.
    (void)host.begin_frame(0.025);
    host.end_frame();
    check(host.view_transitions().state() == ViewTransitionState::Composing,
          "the transition keeps composing before its duration");

    // Jump past the end and tick once to finish: textures release, live UI stays.
    (void)host.begin_frame(2.0);
    host.end_frame();
    check(host.view_transitions().state() == ViewTransitionState::Composing,
          "the progress-1 frame composes once before finishing");
    const tessera::app::HostFrame finish_frame = host.begin_frame(0.016);
    host.end_frame();
    check(host.view_transitions().state() == ViewTransitionState::Idle,
          "the next tick after progress 1 finishes the transition");
    check(host.view_transitions().last_outcome() ==
              tessera::ui::animation::ViewTransitionOutcome::Finished,
          "the transition finished normally");
    check(handle.finished.resolved(), "finished resolves when the transition ends");
    check(near(card.world_bounds().x, 60.0f), "the live scene remains on the new UI");
    // The window still shows the image captured at the start, so the finishing tick draws the live
    // UI once; every later frame is idle (ADR-019, element-transitions-v1 section 2 rule 4).
    check(finish_frame.render.full_redraw && finish_frame.frame_due,
          "the finishing tick redraws the live UI");
    const tessera::app::HostFrame idle_frame = host.begin_frame(0.016);
    host.end_frame();
    check(!idle_frame.render.full_redraw && !idle_frame.frame_due &&
              host.view_transitions().state() == ViewTransitionState::Idle,
          "a static scene after the last shared group stays idle");
}

// State that the new page's first layout reports back (a measured size) is in the new image.
struct Measured {
    tessera::ui::UpdateTicket ticket;
    Node* card = nullptr;
    bool armed = false;
    float captured_width = 0.0f;

    static void after_layout(void* context) {
        auto* self = static_cast<Measured*>(context);
        if (self->armed) {
            self->armed = false;
            self->ticket.schedule();
        }
    }
    static void update(void* context) {
        auto* self = static_cast<Measured*>(context);
        self->card->set_inline_style_text("width", "90px");
        self->card->mark_dirty(Dirty::Style | Dirty::Layout | Dirty::Paint | Dirty::Render);
    }
    static void new_hook(void* context) {
        auto* self = static_cast<Measured*>(context);
        self->captured_width = self->card->bounds().width;
    }
};

void test_new_capture_follows_layout_feedback() {
    Node root(1);
    Node& card = root.add_child(std::make_unique<Node>(2));
    card.set_element_kind("View");
    card.set_class_name("card");
    auto sheet = compile_stylesheet(".card { width: 40px; height: 30px; }");
    ManualClock clock;
    RuntimeLoop loop(clock);
    tessera::ui::UpdateScheduler scheduler;
    AppHost host(root, std::move(sheet), loop, config_for());
    host.set_update_scheduler(&scheduler);
    (void)host.begin_frame(0.0);
    host.end_frame();

    Measured measured;
    measured.card = &card;
    measured.ticket.context = &measured;
    measured.ticket.update = &Measured::update;
    scheduler.attach(measured.ticket);
    host.set_post_layout_hook(&Measured::after_layout, &measured);
    host.view_transitions().set_hooks(
        tessera::ui::animation::ViewTransitionHooks{&measured, nullptr, &Measured::new_hook});
    (void)host.start_view_transition(
        [&]() {
            measured.armed = true;
            card.mark_dirty(Dirty::Style | Dirty::Layout);
        },
        {});
    (void)host.begin_frame(0.0);
    host.end_frame();
    check(near(measured.captured_width, 90.0f), "the new capture sees the measured layout");
    scheduler.detach(measured.ticket);
}

void test_nav_bridge_triggers_host_transition() {
    Node root(1);
    root.set_inline_style_text("background-color", "#101820");
    auto sheet = compile_stylesheet(R"(
.card { position: absolute; left: 10px; top: 10px; width: 40px; height: 30px;
        background-color: #c83030; }
)");
    ManualClock clock;
    RuntimeLoop loop(clock);
    AppHost host(root, std::move(sheet), loop, config_for());
    (void)host.begin_frame(0.0);

    tessera::ui::UpdateScheduler scheduler;
    RouteTableConfig table_config;
    RouteDef home;
    home.id = "home";
    home.path = "/";
    RouteDef detail;
    detail.id = "detail";
    detail.path = "/detail";
    table_config.routes.push_back(home);
    table_config.routes.push_back(detail);
    auto table = RouteTable::create(table_config);
    check(table.has_value(), "route table builds");
    if (!table.has_value()) {
        return;
    }
    NavController nav(*table, scheduler, NavControllerConfig{});
    (void)nav.push("/");
    nav.commit();
    (void)host.begin_frame(0.0);

    tessera::ui::animation::ViewTransitionSpec spec;
    spec.duration_ms = 200.0f;
    spec.easing = tessera::ui::animation::Easing{};
    NavViewTransitionBridge configured(host, spec);
    configured.install(nav);

    check(configured.starts() == 0, "no transition before a route change");
    check(nav.push("/detail").has_value(), "push accepted");
    check(nav.commit(), "commit publishes the new route");
    check(configured.starts() == 1, "the NavController hook started one transition");
    check(configured.last_kind() == NavTransitionKind::Push, "the bridge saw a push");
    check(configured.last_from_route() == "home" && configured.last_to_route() == "detail",
          "the bridge observed the committed route change");
    check(host.view_transitions().needs_tick(), "the host is woken with the pending transition");
    (void)host.begin_frame(0.0);
    check(host.view_transitions().state() == ViewTransitionState::Composing,
          "the host composed the navigator transition");
    check(host.view_transitions().transition_counter() >= 1, "the host counter advanced");

    (void)nav.back();
    nav.commit();
    check(configured.starts() == 2, "a committed pop starts another transition");
    check(configured.last_kind() == NavTransitionKind::Pop, "the bridge saw a pop");
    (void)host.begin_frame(0.0);
    check(host.view_transitions().state() == ViewTransitionState::Composing,
          "the interruption starts composing the new transition");
    configured.uninstall(nav);
    (void)nav.push("/detail");
    nav.commit();
    check(configured.starts() == 2, "uninstall removes the hook");
}

} // namespace

int main() {
    test_host_capture_update_and_live_scene();
    test_new_capture_follows_layout_feedback();
    test_nav_bridge_triggers_host_transition();
    if (failures != 0) {
        tessera::testing::err() << "app_host_view_transition: failed with " << failures
                                << " failures\n";
        return 1;
    }
    return 0;
}

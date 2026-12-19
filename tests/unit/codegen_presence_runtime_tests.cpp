// SPDX-License-Identifier: MIT

// ADR-139 presence runtime tests: the generated `Presence` component's state machine (reverse,
// retarget, layout keep/pop), wait-mode visual hiding and focus deferral, reduced motion and
// battery-saver instant paths, both caps with TESSERA_PRESENCE_TIMEOUT, and the scene gates that
// skip an exiting node (hit testing, focus, accessibility and automation). Element transitions
// v1 section 11.

#include "Presence.hpp"
#include "a11y_test_helpers.hpp"
#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/accessibility/a11y_tree.hpp"
#include "tessera/ui/automation/scene_snapshot.hpp"
#include "tessera/ui/automation/snapshot_json.hpp"
#include "tessera/ui/scene/focus.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/style/selector/pseudo_state.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string_view text_of(const ui::Node& node) {
    const auto& paint = node.paint_data();
    return paint ? std::string_view(paint->text) : std::string_view();
}

ui::Node* find_text(ui::Node& node, std::string_view text) {
    if (text_of(node) == text) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (ui::Node* found = find_text(*child, text)) {
            return found;
        }
    }
    return nullptr;
}

ui::Node& root_of(ui::Node& scene) {
    return *scene.children()[0];
}

bool entering(const ui::Node& node) {
    return ui::style::has_state(node.pseudo_state(), ui::style::PseudoState::Entering);
}

bool exiting(const ui::Node& node) {
    return ui::style::has_state(node.pseudo_state(), ui::style::PseudoState::Exiting);
}

struct Rig {
    presence::Presence component;
    ui::Node scene{1000};
    ui::UpdateScheduler scheduler;
    bool animating = false;
    std::vector<std::string> diagnostics;

    Rig(bool open, std::vector<std::string> items) {
        component.set_open(open);
        component.set_items(std::move(items));
        component.build(scene);
        scheduler.set_presence_animating(&animating_thunk, this);
        scheduler.set_diagnostic_sink(this, &diagnostic_thunk);
        component.attach_scheduler(scheduler);
        scheduler.flush();
    }

    ~Rig() {
        component.detach_scheduler(scheduler);
    }

    static bool animating_thunk(void* context, const ui::Node&) {
        return static_cast<Rig*>(context)->animating;
    }
    static void diagnostic_thunk(void* context, const char* code) {
        static_cast<Rig*>(context)->diagnostics.emplace_back(code);
    }

    void flush() {
        scheduler.flush();
    }
    void style_sync() {
        (void)scheduler.tick_presence(0.0, true);
        scheduler.flush();
    }
    void tick(double dt) {
        (void)scheduler.tick_presence(dt, false);
        scheduler.flush();
    }
    ui::Node& root() {
        return root_of(scene);
    }
};

void test_initial_and_layout_transitions() {
    Rig rig(false, {"a", "b"});
    ui::Node& root = rig.root();
    check(find_text(root, "Header") != nullptr, "static header is present");
    check(find_text(root, "Keep") == nullptr, "initially absent keep branch");
    check(find_text(root, "Pop") == nullptr, "initially absent pop branch");
    ui::Node* const wait_b = find_text(root, "WaitB");
    check(wait_b != nullptr && !entering(*wait_b) && !wait_b->presence_exiting(),
          "initial=false child present at mount starts Present");
    ui::Node* const intro = find_text(root, "Intro");
    check(intro != nullptr && entering(*intro), "initial=true child starts Entering");
    ui::Node* const row_a = find_text(root, "a");
    ui::Node* const row_b = find_text(root, "b");
    check(row_a != nullptr && row_b != nullptr, "initial keyed-list rows exist");
    check(!entering(*row_a) && !entering(*row_b), "initial rows skip :entering");
    rig.style_sync();
    check(!entering(*intro), "no-animation Entering completes on the style-synced pass");

    rig.component.set_open(true);
    rig.flush();
    ui::Node* const keep = find_text(root, "Keep");
    ui::Node* const pop = find_text(root, "Pop");
    ui::Node* const wait_a = find_text(root, "WaitA");
    ui::Node* const wait_b_now = find_text(root, "WaitB");
    check(keep != nullptr && entering(*keep), "keep branch enters with :entering");
    check(pop != nullptr && entering(*pop), "pop branch enters with :entering");
    check(wait_a != nullptr && wait_a->presence_wait_hidden() && !wait_a->rendered(),
          "wait-mode new child is hidden until the old child leaves");
    check(!wait_a->presence_exiting() && !entering(*wait_a),
          "hidden wait child has no :entering yet");
    check(wait_b_now == wait_b, "exiting wait branch is the same node");
    check(exiting(*wait_b_now) && wait_b_now->presence_exiting(), "old wait child exits");
    check(wait_b_now->presence_out_of_flow(), "wait mode forces layout=pop on the exit");

    // Toggle back while every transition is still in flight: reverse keep/pop, retarget and drop
    // the never-shown hidden child.
    rig.component.set_open(false);
    rig.flush();
    check(find_text(root, "Keep") == keep && find_text(root, "Pop") == pop,
          "rapid toggle reverses the same keep/pop nodes");
    check(keep->presence_exiting() && exiting(*keep) && !entering(*keep),
          "entering retargets to exiting on the keep branch");
    check(!keep->presence_out_of_flow(), "layout=keep keeps its box while exiting");
    check(pop->presence_exiting() && exiting(*pop) && pop->presence_out_of_flow(),
          "layout=pop leaves flow at the exit commit");
    check(find_text(root, "WaitA") == nullptr, "never-shown wait child is detached at once");
    check(find_text(root, "WaitB") == wait_b && !wait_b->presence_exiting() && !exiting(*wait_b),
          "exiting -> present reversal keeps the same node and clears :exiting");

    // Reverse on the next toggle while keep/pop are exiting.
    rig.component.set_open(true);
    rig.flush();
    check(find_text(root, "Keep") == keep && !keep->presence_exiting() && !exiting(*keep),
          "exiting -> present reversal returns the keep node to Present");
    check(find_text(root, "Pop") == pop && !pop->presence_exiting() && !pop->presence_out_of_flow(),
          "reversal clears layout pop's out-of-flow flag");

    // Switch off again, settle the no-animation exits, and remove both nodes.
    rig.component.set_open(false);
    rig.flush();
    check(keep->presence_exiting() && pop->presence_exiting(), "both branches begin exiting");
    rig.style_sync();
    check(find_text(root, "Keep") == nullptr && find_text(root, "Pop") == nullptr,
          "no-animation exits are removed on the style-synced pass");
}

void test_wait_mode_and_reduced_motion() {
    Rig rig(false, {});
    rig.style_sync();
    rig.component.set_open(true);
    rig.flush();
    ui::Node& root = rig.root();
    ui::Node* const wait_a = find_text(root, "WaitA");
    ui::Node* const wait_b = find_text(root, "WaitB");
    check(wait_a != nullptr && wait_a->presence_wait_hidden() && !wait_a->rendered(),
          "wait child hidden during exit");
    check(wait_b != nullptr && wait_b->presence_exiting(), "old child is exiting");
    wait_a->set_focusable(true);
    ui::FocusManager focus;
    focus.set_root(rig.scene);
    check(!focus.request_focus(wait_a),
          "a wait-hidden child is not focusable until the old exit ends");
    rig.animating = false;
    rig.style_sync();
    check(find_text(root, "WaitB") == nullptr, "old wait child is removed when its exit ends");
    check(wait_a != nullptr && !wait_a->presence_wait_hidden() && wait_a->rendered(),
          "wait child is revealed after the old exit");
    rig.style_sync();
    check(focus.request_focus(wait_a), "revealed wait child becomes focusable");

    // Reduced motion: no wait delay, the alternative is visible at once while the old exits.
    Rig reduced(false, {});
    reduced.scheduler.set_reduced_motion(true);
    reduced.style_sync();
    reduced.component.set_open(true);
    reduced.flush();
    ui::Node& reduced_root = reduced.root();
    ui::Node* const shown = find_text(reduced_root, "WaitA");
    ui::Node* const leaving = find_text(reduced_root, "WaitB");
    check(shown != nullptr && !shown->presence_wait_hidden() && shown->rendered(),
          "reduced motion shows the new child immediately");
    check(leaving != nullptr && leaving->presence_exiting(),
          "the old child is still leaving under reduced motion");

    // Battery saver / low-power skip: entering is instant (no pseudo) and leaving detaches at once.
    Rig skip(false, {});
    skip.scheduler.set_skip_animations(true);
    skip.style_sync();
    skip.component.set_open(true);
    skip.flush();
    ui::Node& skip_root = skip.root();
    ui::Node* const instant = find_text(skip_root, "Keep");
    check(instant != nullptr && !instant->presence_exiting() && !entering(*instant),
          "skip-animations enters directly in Present with no :entering");
    check(find_text(skip_root, "WaitB") == nullptr,
          "skip-animations removes the leaving child at the commit");
}

void test_caps_and_diagnostic() {
    Rig timeout_rig(true, {});
    timeout_rig.style_sync();
    timeout_rig.animating = true;
    timeout_rig.scheduler.set_presence_limits(ui::PresenceLimits{50u, 32u});
    timeout_rig.component.set_open(false);
    timeout_rig.flush();
    timeout_rig.scheduler.tick_presence(0.0, true);
    timeout_rig.flush();
    timeout_rig.tick(0.06);
    check(!timeout_rig.diagnostics.empty() &&
              timeout_rig.diagnostics.front() == "TESSERA_PRESENCE_TIMEOUT",
          "presenceExitTimeoutMs cap reports TESSERA_PRESENCE_TIMEOUT");
    check(find_text(timeout_rig.root(), "Keep") == nullptr &&
              find_text(timeout_rig.root(), "Pop") == nullptr,
          "timed-out exiting branches are removed");

    Rig cap_rig(false, {"a", "b", "c"});
    cap_rig.scheduler.set_presence_limits(ui::PresenceLimits{10000u, 1u});
    cap_rig.animating = true;
    cap_rig.component.set_items({});
    cap_rig.flush();
    ui::Node& root = cap_rig.root();
    check(find_text(root, "a") == nullptr && find_text(root, "b") == nullptr,
          "presenceMaxExiting removes the oldest exiting rows");
    ui::Node* const c = find_text(root, "c");
    check(c != nullptr && c->parent() != nullptr && c->parent()->presence_exiting(),
          "the newest exiting row stays attached and marked exiting");
}

void test_scene_gates_and_snapshot() {
    ui::Node root(1);
    root.set_bounds({0, 0, 200, 200});
    auto child = std::make_unique<ui::Node>(2);
    child->set_bounds({0, 0, 100, 100});
    child->set_element_kind("Button");
    child->set_focusable(true);
    child->set_automation_id(42);
    ui::Node& node = root.add_child(std::move(child));

    ui::FocusManager focus;
    focus.set_root(root);
    check(focus.request_focus(&node), "focusable node takes focus before exit");
    check(node.hit_test(10.0f, 10.0f), "node is hit while present");
    check(root.hit_test_deep(10.0f, 10.0f) == &node, "deep hit reaches the present child");
    node.set_presence_exiting(true);
    check(!node.hit_test(10.0f, 10.0f), "exiting node is skipped by hit testing");
    check(root.hit_test_deep(10.0f, 10.0f) == &root,
          "deep hit test skips the exiting subtree and hits the parent instead");
    ui::FocusManager after_focus;
    after_focus.set_root(root);
    check(!after_focus.request_focus(&node), "exiting node is not focusable");
    check(!focus.focus_next(root), "exiting node is skipped by sequential focus");

    a11y_test::StubStyles styles;
    ui::a11y::A11ySnapshot a11y;
    const ui::a11y::BuildStats a11y_stats = ui::a11y::build_a11y_tree(root, styles, a11y);
    check(a11y_stats.emitted == 1, "exiting node leaves the accessibility tree");
    auto snapshot = ui::automation::snapshot_scene(root);
    check(snapshot.has_value(), "automation snapshot builds with an exiting node");
    if (snapshot.has_value()) {
        bool found = false;
        for (const ui::automation::UiSnapshotNode& entry : snapshot->nodes) {
            if (entry.presence == "exiting") {
                found = true;
                check(!entry.enabled, "exiting automation node is non-actionable");
            }
        }
        check(found, "exiting node stays in the automation snapshot");
        const std::string json = ui::automation::snapshot_to_json(*snapshot);
        check(json.find("\"presence\":\"exiting\"") != std::string::npos,
              "canonical JSON contains the presence state");
    }
}

void test_zero_presents_after_last_exit() {
    ui::Node host_root(1);
    presence::Presence component;
    component.set_items({});
    component.set_intro(false);
    component.build(host_root);

    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    tessera::app::HostConfig config;
    config.width = 200.0f;
    config.height = 200.0f;
    auto sheet = tessera::ui::style::compile_stylesheet("View { width: 100px; height: 40px; }");
    tessera::app::AppHost host(host_root, std::move(sheet), loop, config);
    ui::UpdateScheduler scheduler;
    host.set_update_scheduler(&scheduler);
    component.attach_scheduler(scheduler);

    (void)host.begin_frame(0.0);
    host.end_frame();
    component.set_open(true);
    (void)host.begin_frame(1.0 / 60.0);
    host.end_frame();
    check(find_text(host_root, "Keep") != nullptr, "keep node attaches through the host");
    component.set_open(false);
    (void)host.begin_frame(1.0 / 60.0);
    host.end_frame();
    check(find_text(host_root, "Keep") == nullptr, "the last exit completes through the host");
    const tessera::app::HostFrame idle = host.begin_frame(1.0 / 60.0);
    host.end_frame();
    check(!idle.frame_due && !idle.render.should_render,
          "zero presents after the last exit settles");
    host.set_update_scheduler(nullptr);
    component.detach_scheduler(scheduler);
}

} // namespace

int main() {
    test_initial_and_layout_transitions();
    test_wait_mode_and_reduced_motion();
    test_caps_and_diagnostic();
    test_scene_gates_and_snapshot();
    test_zero_presents_after_last_exit();
    if (failures != 0) {
        tessera::testing::err() << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}

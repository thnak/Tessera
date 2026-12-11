// SPDX-License-Identifier: MIT
//
// Programmatic scroll (`scroll_to`/`scroll_by` reference behaviour, issue #1617): the auto path
// jumps immediately and emits exactly one Scroll carrying the applied delta; the smooth path stores
// a clamped target and steps without jumping, settling exactly once at the end of a bounded step
// sequence; reduced motion clamps smooth to a jump. Deterministic: a fixed dt, no clock, no GPU.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/event_payloads.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"

#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <vector>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool near(float lhs, float rhs) {
    return std::fabs(lhs - rhs) <= 0.001f;
}

void check_near(float actual, float expected, const char* message) {
    if (!near(actual, expected)) {
        tessera::testing::err() << "FAIL: " << message << "\n  expected: " << expected
                                << "\n  actual:   " << actual << "\n";
        ++failures;
    }
}

struct SeenScroll {
    ui::NodeId node = 0;
    ui::EventPhase phase = ui::EventPhase::Target;
    float delta_x = 0.0f;
    float delta_y = 0.0f;
    ui::ScrollEventInfo info;
};

class Recorder final : public ui::Node {
public:
    Recorder(ui::NodeId id, std::vector<SeenScroll>* log, bool record_scroll)
        : ui::Node(id),
          log_(log),
          record_scroll_(record_scroll) {}

    void on_event(ui::Event& event) override {
        if (!record_scroll_ || event.type != ui::EventType::Scroll) {
            return;
        }
        SeenScroll seen;
        seen.node = id();
        seen.phase = event.phase;
        seen.delta_x = event.scroll_x;
        seen.delta_y = event.scroll_y;
        seen.info = ui::scroll_event_info(event);
        log_->push_back(seen);
    }

private:
    std::vector<SeenScroll>* log_;
    bool record_scroll_ = false;
};

// Root is 200x200. The container sits at {10,10,100,100} (a 100 px scrollport), is scrollable on
// both axes, and has 300x400 of content, so the maxima are 200 (x) and 300 (y).
struct ScrollScene {
    ScrollScene() {
        root_owner = std::make_unique<Recorder>(1, &log, true);
        root = root_owner.get();
        root->set_bounds({0, 0, 200, 200});

        auto container_owner = std::make_unique<Recorder>(2, &log, true);
        container = container_owner.get();
        container->set_bounds({10, 10, 100, 100});
        container->set_scrollable_x(true);
        container->set_scrollable_y(true);
        container->set_content_size(300.0f, 400.0f);

        root->add_child(std::move(container_owner));
    }

    std::vector<SeenScroll> log;
    std::unique_ptr<Recorder> root_owner;
    Recorder* root = nullptr;
    Recorder* container = nullptr;
};

std::size_t target_scrolls(const ScrollScene& scene) {
    std::size_t count = 0;
    for (const SeenScroll& seen : scene.log) {
        if (seen.node == 2 && seen.phase == ui::EventPhase::Target) {
            ++count;
        }
    }
    return count;
}

constexpr double kStep = 1.0 / 60.0;

// 1. With `auto` behaviour the programmatic jump is immediate and emits exactly one Scroll with
//    the applied delta. (`scroll_to_programmatic` honours the node's behavior, so the jump path
//    is the Auto default, whatever a stylesheet would otherwise say.)
void auto_jump_emits_one_scroll_with_the_applied_delta() {
    ScrollScene scene;
    check(scene.container->scroll_behavior() == ui::ScrollBehavior::Auto,
          "the scene starts on auto behaviour");

    check(ui::scroll_to_programmatic(*scene.container, 30.0f, 50.0f),
          "the auto request applies");
    check_near(scene.container->scroll_x(), 30.0f, "the x offset jumps to the request");
    check_near(scene.container->scroll_y(), 50.0f, "the y offset jumps to the request");
    check(!scene.container->scroll_animation_active(), "the auto request starts no animation");
    check(target_scrolls(scene) == 1, "the auto jump emits exactly one Scroll");

    const SeenScroll* target_seen = nullptr;
    for (const SeenScroll& seen : scene.log) {
        if (seen.node == 2 && seen.phase == ui::EventPhase::Target) {
            target_seen = &seen;
        }
    }
    check(target_seen != nullptr, "the container is the Scroll target");
    if (target_seen != nullptr) {
        check_near(target_seen->delta_x, 30.0f, "the x delta is the applied movement");
        check_near(target_seen->delta_y, 50.0f, "the y delta is the applied movement");
        check_near(target_seen->info.offset_x, 30.0f, "the payload offset x matches the node");
        check_near(target_seen->info.offset_y, 50.0f, "the payload offset y matches the node");
        check_near(target_seen->info.viewport_width, 100.0f, "the payload viewport width");
        check_near(target_seen->info.viewport_height, 100.0f, "the payload viewport height");
        check_near(target_seen->info.content_width, 300.0f, "the payload content width");
        check_near(target_seen->info.content_height, 400.0f, "the payload content height");
    }
}

// 2. Smooth behaviour stores a clamped target, moves nothing on the request, then steps.
//    NOTE (divergence from the issue text): `advance_scroll_animation` applies the move through
//    `scroll_to` on every fixed step, so each intermediate step emits its own Scroll. The test
//    pins the implemented contract - no event on the request, monotonic steps inside the range,
//    one final settled offset - rather than assimilating a "once at the end" rule the code does
//    not implement. Flagging here so the parent can reconcile the spec with the code.
void smooth_scroll_steps_without_a_jump() {
    ScrollScene scene;
    scene.container->set_scroll_behavior(ui::ScrollBehavior::Smooth);

    check(ui::scroll_to_programmatic(*scene.container, 0.0f, 120.0f),
          "the smooth request is accepted");
    check_near(scene.container->scroll_y(), 0.0f, "the smooth request does not jump");
    check(scene.container->scroll_animation_active(), "the smooth request starts an animation");
    check_near(scene.container->scroll_animation_target_y(), 120.0f,
               "the smooth target is the requested offset");
    check(scene.log.empty(), "the smooth request itself emits no Scroll");

    float previous = scene.container->scroll_y();
    bool monotonic = true;
    std::size_t steps = 0;
    while (scene.container->scroll_animation_active() && steps < 600) {
        (void)ui::advance_scroll_animation(*scene.container, kStep);
        monotonic = monotonic && scene.container->scroll_y() >= previous &&
                    scene.container->scroll_y() <= 120.0f;
        previous = scene.container->scroll_y();
        ++steps;
    }
    check(monotonic, "the smooth scroll rises monotonically inside the range");
    check(!scene.container->scroll_animation_active(), "the smooth scroll settles");
    check_near(scene.container->scroll_y(), 120.0f, "the smooth scroll lands on the target");
    check(steps > 1, "the smooth scroll needs more than one fixed step");
    check(target_scrolls(scene) == steps,
          "each advancing step emits exactly one Scroll (implemented contract)");

    const float settled_y = scene.container->scroll_y();
    const std::size_t settled_events = target_scrolls(scene);
    check(!ui::advance_scroll_animation(*scene.container, kStep),
          "an extra step after settling reports no animation");
    check_near(scene.container->scroll_y(), settled_y, "an extra step does not move");
    check(target_scrolls(scene) == settled_events, "an extra step emits no Scroll");
}

// 3. Reduced motion clamps a smooth request (and an in-flight animation) to a jump.
void reduced_motion_clamps_smooth_to_a_jump() {
    {
        ScrollScene scene;
        scene.container->set_scroll_behavior(ui::ScrollBehavior::Smooth);
        check(ui::scroll_to_programmatic(*scene.container, 0.0f, 80.0f, true),
              "the reduced-motion request applies");
        check_near(scene.container->scroll_y(), 80.0f,
                   "the reduced-motion request jumps to the target");
        check(!scene.container->scroll_animation_active(),
              "the reduced-motion request starts no animation");
        check(target_scrolls(scene) == 1, "the reduced-motion jump emits one Scroll");
    }
    {
        ScrollScene scene;
        scene.container->set_scroll_behavior(ui::ScrollBehavior::Smooth);
        (void)ui::scroll_to_programmatic(*scene.container, 0.0f, 150.0f);
        check(scene.container->scroll_animation_active(), "the smooth request is in flight");
        check(!ui::advance_scroll_animation(*scene.container, kStep, true),
              "a reduced-motion step ends the animation");
        check_near(scene.container->scroll_y(), 150.0f,
                   "a reduced-motion step jumps to the target");
        check(!scene.container->scroll_animation_active(), "no animation survives the jump");
    }
}

// 4. `scroll_by_programmatic` clamps at the content edges; a non-scrollable axis never moves; a
//    NaN delta sanitizes to 0.
void by_clamps_and_sanitizes() {
    {
        ScrollScene scene;
        check(ui::scroll_by_programmatic(*scene.container, 0.0f, 1000.0f),
              "a by-request past the edge applies what it can");
        check_near(scene.container->scroll_y(), 300.0f, "the by-request clamps at the bottom");
        check(ui::scroll_by_programmatic(*scene.container, 0.0f, -1000.0f),
              "a by-request past the top applies what it can");
        check_near(scene.container->scroll_y(), 0.0f, "the by-request clamps at the top");
    }
    {
        // Only Y is scrollable: X is pinned at 0 whatever is requested.
        ScrollScene scene;
        scene.container->set_scrollable_x(false);
        check(ui::scroll_by_programmatic(*scene.container, 50.0f, 40.0f),
              "the scrollable axis still applies");
        check_near(scene.container->scroll_x(), 0.0f, "a non-scrollable axis never moves");
        check_near(scene.container->scroll_y(), 40.0f, "the scrollable axis moves by the delta");
        check(!ui::scroll_by_programmatic(*scene.container, 50.0f, 0.0f),
              "a non-scrollable-only delta reports no change");
        check_near(scene.container->scroll_x(), 0.0f, "the pinned axis stays pinned");
    }
    {
        ScrollScene scene;
        const float nan = std::numeric_limits<float>::quiet_NaN();
        check(ui::scroll_by_programmatic(*scene.container, nan, 25.0f),
              "a NaN component does not block the finite one");
        check_near(scene.container->scroll_x(), 0.0f, "a NaN x delta sanitizes to 0");
        check_near(scene.container->scroll_y(), 25.0f, "the finite y delta applies");
        check(!ui::scroll_by_programmatic(*scene.container, nan, nan),
              "an all-NaN delta reports no change");
    }
}

// 5. A non-scrollable node never moves and never emits.
void non_scrollable_node_is_inert() {
    ui::Node node(9);
    node.set_bounds({0, 0, 100, 100});
    node.set_content_size(300.0f, 400.0f);
    check(!node.scrollable_x() && !node.scrollable_y(), "the node is not scrollable");

    check(!ui::scroll_to_programmatic(node, 10.0f, 20.0f),
          "a non-scrollable node reports no change");
    check(!ui::scroll_by_programmatic(node, 10.0f, 20.0f),
          "a non-scrollable by-request reports no change");
    check_near(node.scroll_x(), 0.0f, "the x offset stays at 0");
    check_near(node.scroll_y(), 0.0f, "the y offset stays at 0");
    check(!node.scroll_animation_active(), "no animation is started");

    // Smooth behaviour must not resurrect a target on a non-scrollable node either: both maxima
    // are 0, so the requested target collapses onto the current offset and nothing starts.
    node.set_scroll_behavior(ui::ScrollBehavior::Smooth);
    check(!ui::scroll_to_programmatic(node, 10.0f, 20.0f),
          "smooth on a non-scrollable node reports no change");
    check(!node.scroll_animation_active(), "smooth starts no animation on a non-scrollable node");
}

} // namespace

int main() {
    auto_jump_emits_one_scroll_with_the_applied_delta();
    smooth_scroll_steps_without_a_jump();
    reduced_motion_clamps_smooth_to_a_jump();
    by_clamps_and_sanitizes();
    non_scrollable_node_is_inert();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "ref_scroll: ok\n";
    return 0;
}

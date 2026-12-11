// SPDX-License-Identifier: MIT
//
// TickHost integration (ADR-134): FramePipeline owns a borrowed list of per-frame content hosts,
// pushes the animation runtime's reduced-motion flag before advancing them, ticks each exactly
// once with the frame's dt, and wakes the loop while any host still owes a frame.

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/motion_figure_host.hpp"
#include "tessera/ui/animation/timeline_player.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace {

namespace path = tessera::rendering::path;
using tessera::rendering::DamageAccumulator;
using tessera::rendering::DamageConfig;
using tessera::rendering::rhi::Extent2D;
using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;
using tessera::ui::Dirty;
using tessera::ui::DirtyPass;
using tessera::ui::has_flag;
using tessera::ui::Node;
using tessera::ui::animation::AnimationRuntime;
using tessera::ui::animation::MotionFigureHost;
using tessera::ui::animation::MotionPath;
using tessera::ui::animation::MotionSpeed;
using tessera::ui::animation::ScalarTrack;
using tessera::ui::animation::Timeline;
using tessera::ui::animation::TimelinePlayer;
using tessera::ui::animation::TrackId;
using tessera::ui::frame::FramePipeline;
using tessera::ui::frame::FrameRender;
using tessera::ui::frame::TickHost;
using tessera::ui::layout::DamageTracker;

constexpr double kDt = 1.0 / 60.0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "frame_pipeline_tick_host: " << message << "\n";
    }
    return condition;
}

void clear_tree(Node& node) {
    node.clear_dirty(Dirty::All);
    for (const auto& child : node.children()) {
        clear_tree(*child);
    }
}

struct Fixture {
    Fixture()
        : root(1),
          loop(clock),
          damage(DamageConfig{Extent2D{200, 200}, 8}),
          pipeline(animations, loop, tracker, damage, dirty) {
        root.set_bounds({0, 0, 200, 200});
        root.add_child(std::make_unique<Node>(2)).set_bounds({10, 10, 20, 20});
        clear_tree(root);
    }

    [[nodiscard]] Node* child() {
        return root.children().front().get();
    }

    Node root;
    ManualClock clock;
    RuntimeLoop loop;
    AnimationRuntime animations;
    DamageAccumulator damage;
    DamageTracker tracker;
    DirtyPass dirty;
    FramePipeline pipeline;
};

class FakeTickHost final : public TickHost {
public:
    enum class Event {
        kReducedMotion,
        kAdvance,
    };

    void set_reduced_motion(bool enabled) override {
        reduced_calls.push_back(enabled);
        events.push_back(Event::kReducedMotion);
    }

    [[nodiscard]] bool advance(double dt_seconds) override {
        advance_calls.push_back(dt_seconds);
        events.push_back(Event::kAdvance);
        if (mark_node != nullptr) {
            mark_node->mark_dirty(mark_flags);
        }
        return awake;
    }

    std::vector<bool> reduced_calls;
    std::vector<double> advance_calls;
    std::vector<Event> events;
    bool awake = true;
    Node* mark_node = nullptr;
    Dirty mark_flags = Dirty::Clean;
};

bool test_registration_is_pointer_identity() {
    Fixture fx;
    FakeTickHost host;
    if (!expect(fx.pipeline.add_tick_host(host), "first registration succeeds")) {
        return false;
    }
    if (!expect(!fx.pipeline.add_tick_host(host), "duplicate registration returns false")) {
        return false;
    }
    if (!expect(fx.pipeline.remove_tick_host(host), "removing a registered host returns true")) {
        return false;
    }
    return expect(!fx.pipeline.remove_tick_host(host), "removing an absent host returns false");
}

bool test_tick_advances_once_with_frame_dt() {
    Fixture fx;
    FakeTickHost host;
    host.awake = false;
    (void)fx.pipeline.add_tick_host(host);
    fx.loop.reset();
    (void)fx.pipeline.tick(fx.root, kDt);
    return expect(host.advance_calls.size() == 1, "host advances exactly once per tick") &&
           expect(host.advance_calls[0] == kDt, "host receives the frame's dt") &&
           expect(host.reduced_calls.size() == 1 && !host.reduced_calls[0],
                  "the default reduced-motion value is pushed") &&
           expect(host.events.size() == 2 &&
                      host.events[0] == FakeTickHost::Event::kReducedMotion &&
                      host.events[1] == FakeTickHost::Event::kAdvance,
                  "reduced motion is pushed before the advance");
}

bool test_reduced_motion_pushed_every_tick() {
    Fixture fx;
    FakeTickHost host;
    host.awake = false;
    (void)fx.pipeline.add_tick_host(host);
    fx.animations.set_reduced_motion(true);
    (void)fx.pipeline.tick(fx.root, kDt);
    if (!expect(host.reduced_calls.size() == 1 && host.reduced_calls[0],
                "a true reduced-motion value reaches the host")) {
        return false;
    }
    // The pipeline pushes every frame; the host is what dedupes the forwarding to its players.
    (void)fx.pipeline.tick(fx.root, kDt);
    return expect(host.reduced_calls.size() == 2 && host.reduced_calls[1],
                  "an unchanged reduced-motion value is still pushed") &&
           expect(host.advance_calls.size() == 2, "advance stays once per host per tick");
}

bool test_awake_host_wakes_the_loop() {
    Fixture fx;
    FakeTickHost host;
    host.awake = true;
    (void)fx.pipeline.add_tick_host(host);
    fx.loop.reset();
    (void)fx.pipeline.tick(fx.root, kDt);
    if (!expect(fx.loop.should_render(), "an awake host requests a frame")) {
        return false;
    }
    fx.loop.reset();
    host.awake = false;
    (void)fx.pipeline.tick(fx.root, kDt);
    return expect(!fx.loop.should_render(), "a settled host requests no frame");
}

bool test_host_damage_reaches_the_frame() {
    Fixture fx;
    FakeTickHost host;
    host.awake = false;
    host.mark_node = fx.child();
    host.mark_flags = Dirty::Paint | Dirty::Render;
    (void)fx.pipeline.add_tick_host(host);
    fx.loop.reset();
    (void)fx.pipeline.tick(fx.root, kDt);
    const FrameRender render = fx.pipeline.finish_frame(fx.root);
    return expect(render.should_render, "damage marked inside advance triggers a render") &&
           expect(render.damage.rects > 0, "damage marked inside advance produces rects");
}

bool test_real_motion_figure_host_advances() {
    Fixture fx;
    Node* const node = fx.child();
    TimelinePlayer player(Timeline{1.0});
    const TrackId track = player.timeline().add_track(ScalarTrack{{0.0, 1.0}, 0.0, 1.0, {}});
    MotionFigureHost host;
    MotionFigureHost::Figure figure;
    figure.path = MotionPath(std::vector<path::PathSegment>{
        {path::SegmentKind::move_to, {0.0F, 30.0F}, {}, {}},
        {path::SegmentKind::line_to, {100.0F, 30.0F}, {}, {}},
    });
    figure.track = track;
    figure.speed = MotionSpeed::linear();
    if (!expect(host.attach(*node, std::move(figure), player), "figure attached")) {
        return false;
    }
    player.play();
    clear_tree(fx.root);
    if (!expect(fx.pipeline.add_tick_host(host), "real host registered")) {
        return false;
    }
    fx.loop.reset();
    (void)fx.pipeline.tick(fx.root, kDt);
    return expect(player.timeline().time() > 0.0, "pipeline advanced the figure's player") &&
           expect(has_flag(node->dirty(), Dirty::Paint), "pipeline dirtied the figure's node") &&
           expect(fx.loop.should_render(), "a playing host requests the next frame");
}

bool test_real_motion_figure_host_reduced_motion() {
    Fixture fx;
    Node* const node = fx.child();
    TimelinePlayer player(Timeline{1.0});
    const TrackId track = player.timeline().add_track(ScalarTrack{{0.0, 1.0}, 0.0, 1.0, {}});
    MotionFigureHost host;
    MotionFigureHost::Figure figure;
    figure.path = MotionPath(std::vector<path::PathSegment>{
        {path::SegmentKind::move_to, {0.0F, 30.0F}, {}, {}},
        {path::SegmentKind::line_to, {100.0F, 30.0F}, {}, {}},
    });
    figure.track = track;
    figure.speed = MotionSpeed::linear();
    if (!expect(host.attach(*node, std::move(figure), player), "figure attached")) {
        return false;
    }
    player.play();
    if (!expect(fx.pipeline.add_tick_host(host), "real host registered")) {
        return false;
    }
    fx.animations.set_reduced_motion(true);
    fx.loop.reset();
    (void)fx.pipeline.tick(fx.root, kDt);
    // The host forwards the flag to its player, which seeks to the poster and pauses; the
    // settled host then owes no further frame.
    return expect(player.reduced_motion(), "the host forwarded reduced motion to its player") &&
           expect(!player.playing(), "reduced motion paused the player at its poster") &&
           expect(!fx.loop.should_render(), "a reduced-motion host requests no frame");
}

} // namespace

int main() {
    bool ok = true;
    ok = test_registration_is_pointer_identity() && ok;
    ok = test_tick_advances_once_with_frame_dt() && ok;
    ok = test_reduced_motion_pushed_every_tick() && ok;
    ok = test_awake_host_wakes_the_loop() && ok;
    ok = test_host_damage_reaches_the_frame() && ok;
    ok = test_real_motion_figure_host_advances() && ok;
    ok = test_real_motion_figure_host_reduced_motion() && ok;
    return ok ? 0 : 1;
}

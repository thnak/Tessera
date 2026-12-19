// SPDX-License-Identifier: MIT
//
// AppHost registration forwarding (ADR-135): an app registers a borrowed TickHost and node paint
// hooks on the public host instead of reaching into the private FramePipeline. Going through the
// host must advance the host exactly once per begin_frame(), push reduced motion before the
// advance, wake the loop while the host owes a frame, route painted hooks in registration order
// before the direct hook, and keep every registration across a resize (the pipeline is retargeted
// in place, never rebuilt). Headless: ManualClock, no GPU, no window.

#include "tessera/app/host.hpp"
#include "tessera/rendering/path/path_model.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/motion_figure_host.hpp"
#include "tessera/ui/animation/timeline_player.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <memory>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace path = tessera::rendering::path;
using tessera::app::AppHost;
using tessera::app::HostConfig;
using tessera::rendering::rhi::Rect;
using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;
using tessera::ui::Node;
using tessera::ui::animation::MotionFigureHost;
using tessera::ui::animation::MotionPath;
using tessera::ui::animation::MotionSpeed;
using tessera::ui::animation::ScalarTrack;
using tessera::ui::animation::Timeline;
using tessera::ui::animation::TimelinePlayer;
using tessera::ui::animation::TrackId;
using tessera::ui::frame::TickHost;
using tessera::ui::paint::NodePaintHook;
using tessera::ui::paint::PaintSink;

constexpr double kDt = 1.0 / 60.0;
constexpr std::string_view kCss = ".root { color: #ffffff; }";

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_host_registration: " << message << "\n";
        ++failures;
    }
    return condition;
}

// A no-op sink: the paint-hook cases assert invocation order, not emitted draws.
class NullSink final : public PaintSink {
public:
    void fill_rect(const Rect&, const tessera::rendering::rhi::Color&) override {}
    void fill_rounded_rect(const Rect&, const tessera::rendering::rhi::Color&, float) override {}
};

// Records only fill_rect geometry, so a figure route is observable as rectangles.
class RectSink final : public PaintSink {
public:
    void fill_rect(const Rect& rect, const tessera::rendering::rhi::Color&) override {
        rects.push_back(rect);
    }
    void fill_rounded_rect(const Rect&, const tessera::rendering::rhi::Color&, float) override {}

    std::vector<Rect> rects;
};

// Counts advances, records the dt and the reduced-motion value, and can owe a later frame.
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
        return awake;
    }

    std::vector<bool> reduced_calls;
    std::vector<double> advance_calls;
    std::vector<Event> events;
    bool awake = false;
};

// Appends its tag to a shared log so relative paint order is checkable.
class RecordingHook final : public NodePaintHook {
public:
    RecordingHook(std::vector<int>& log, int tag)
        : log_(log),
          tag_(tag) {}

    void paint_node_content(const Node&, const Rect&, float, PaintSink&) const override {
        log_.push_back(tag_);
    }

private:
    std::vector<int>& log_;
    int tag_;
};

tessera::ui::style::PreparedStyleSheet prepared_sheet() {
    return tessera::ui::style::prepare_stylesheet(kCss);
}

HostConfig config() {
    HostConfig result;
    result.width = 200.0f;
    result.height = 120.0f;
    return result;
}

void frame(AppHost& host) {
    (void)host.begin_frame(kDt);
    host.end_frame();
}

// (a) Registration is pointer identity, one advance per frame with the frame's dt, and an awake
// host wakes the loop while a settled one does not.
void test_registration_and_tick() {
    Node root(1);
    root.set_class_name("root");
    ManualClock clock;
    RuntimeLoop loop(clock);
    AppHost host(root, prepared_sheet(), loop, config());

    FakeTickHost fake;
    expect(host.add_tick_host(fake), "first registration succeeds");
    expect(!host.add_tick_host(fake), "duplicate registration returns false");

    loop.reset();
    frame(host);
    expect(fake.advance_calls.size() == 1, "the host advances exactly once per begin_frame");
    expect(fake.advance_calls[0] == kDt, "the host receives the frame's dt");
    expect(!loop.should_render(), "a settled host requests no frame");

    fake.awake = true;
    loop.reset();
    frame(host);
    expect(fake.advance_calls.size() == 2, "the second frame advances once");
    expect(loop.should_render(), "an awake host wakes the loop");

    expect(host.remove_tick_host(fake), "removing a registered host returns true");
    expect(!host.remove_tick_host(fake), "removing an absent host returns false");

    loop.reset();
    frame(host);
    expect(fake.advance_calls.size() == 2, "a removed host no longer advances");
}

// (b) A reduced-motion change reaches the host before its advance, on the next frame.
void test_reduced_motion_pushed_before_advance() {
    Node root(1);
    root.set_class_name("root");
    ManualClock clock;
    RuntimeLoop loop(clock);
    AppHost host(root, prepared_sheet(), loop, config());

    FakeTickHost fake;
    expect(host.add_tick_host(fake), "tick host registered");

    host.set_reduced_motion(true);
    loop.reset();
    frame(host);
    expect(fake.reduced_calls.size() == 1 && fake.reduced_calls[0],
           "the true reduced-motion value is pushed");
    expect(fake.events.size() == 2 && fake.events[0] == FakeTickHost::Event::kReducedMotion &&
               fake.events[1] == FakeTickHost::Event::kAdvance,
           "reduced motion is pushed before the advance");
}

// (c) Registered hooks paint in registration order, then the direct hook, inside the node's slot.
void test_paint_hooks_registered_then_direct() {
    Node root(1);
    root.set_class_name("root");
    ManualClock clock;
    RuntimeLoop loop(clock);
    AppHost host(root, prepared_sheet(), loop, config());

    std::vector<int> log;
    RecordingHook registered(log, 1);
    RecordingHook direct(log, 2);
    expect(host.add_node_paint_hook(registered), "paint hook registration succeeds");
    expect(!host.add_node_paint_hook(registered), "duplicate paint registration returns false");
    host.set_node_paint_hook(&direct);

    frame(host);
    NullSink sink;
    (void)host.paint_scene(sink);
    expect(log.size() >= 2 && log[0] == 1 && log[1] == 2,
           "the registered hook paints before the direct hook");

    expect(host.remove_node_paint_hook(registered), "removing a registered hook returns true");
    expect(!host.remove_node_paint_hook(registered), "removing an absent hook returns false");
    host.set_node_paint_hook(nullptr);
}

// (d) A resize keeps the same pipeline, so registrations survive without re-adding.
void test_registrations_survive_resize() {
    Node root(1);
    root.set_class_name("root");
    ManualClock clock;
    RuntimeLoop loop(clock);
    AppHost host(root, prepared_sheet(), loop, config());

    FakeTickHost fake;
    std::vector<int> log;
    RecordingHook hook(log, 1);
    expect(host.add_tick_host(fake), "tick host registered");
    expect(host.add_node_paint_hook(hook), "paint hook registered");

    frame(host);
    expect(fake.advance_calls.size() == 1, "first frame advances the host");

    host.resize(400.0f, 300.0f, 1.0f);
    frame(host);
    expect(fake.advance_calls.size() == 2, "the tick host still advances after a resize");

    log.clear();
    NullSink sink;
    (void)host.paint_scene(sink);
    expect(!log.empty() && log[0] == 1, "the paint hook still fires after a resize, no re-add");
}

// (e) A real MotionFigureHost registered only through AppHost advances its player and paints.
void test_real_motion_figure_host_through_app_host() {
    Node root(1);
    root.set_class_name("root");
    Node& figure_node = root.add_child(std::make_unique<Node>(2));
    figure_node.set_inline_style_text("width", "120px");
    figure_node.set_inline_style_text("height", "60px");

    ManualClock clock;
    RuntimeLoop loop(clock);
    AppHost host(root, prepared_sheet(), loop, config());

    TimelinePlayer player(Timeline{1.0});
    const TrackId track = player.timeline().add_track(ScalarTrack{{0.0, 1.0}, 0.0, 1.0, {}});
    MotionFigureHost figure_host;
    MotionFigureHost::Figure figure;
    figure.path = MotionPath(std::vector<path::PathSegment>{
        {path::SegmentKind::move_to, {0.0F, 30.0F}, {}, {}},
        {path::SegmentKind::line_to, {100.0F, 30.0F}, {}, {}},
    });
    figure.track = track;
    figure.speed = MotionSpeed::linear();
    expect(figure_host.attach(figure_node, std::move(figure), player), "figure attached");
    player.play();

    expect(host.add_tick_host(figure_host), "real tick host registered on the AppHost");
    expect(host.add_node_paint_hook(figure_host), "real paint hook registered on the AppHost");

    (void)host.begin_frame(0.25);
    expect(player.timeline().time() > 0.0, "the AppHost advanced the figure's player");

    RectSink sink;
    (void)host.paint_scene(sink);
    expect(!sink.rects.empty(), "the figure route painted through the AppHost's paint path");

    expect(host.remove_node_paint_hook(figure_host), "teardown removes the paint hook");
    expect(host.remove_tick_host(figure_host), "teardown removes the tick host");
    host.end_frame();
}

} // namespace

int main() {
    test_registration_and_tick();
    test_reduced_motion_pushed_before_advance();
    test_paint_hooks_registered_then_direct();
    test_registrations_survive_resize();
    test_real_motion_figure_host_through_app_host();
    return failures == 0 ? 0 : 1;
}

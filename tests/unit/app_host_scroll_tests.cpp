// SPDX-License-Identifier: MIT
//
// The host half of notched-wheel smoothing and the overlay scrollbar (docs/specs/
// interaction-defaults-v1.md section 7, issue #1274). `AppHost::begin_frame` must step the smooth
// scroll and the thumb's hold and fade, keep the loop awake while either moves, and then go back to
// zero frames: the static-UI rule of ADR-018 and ADR-019. Headless: scripted wheel input, a fixed
// dt, a counting paint sink.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cmath>
#include <cstddef>
#include <memory>
#include <utility>

namespace {

using tessera::ui::Node;

constexpr double kStep = 1.0 / 60.0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_host_scroll: " << message << "\n";
    }
    return condition;
}

class NullSink final : public tessera::ui::paint::PaintSink {
public:
    void fill_rect(const tessera::rendering::rhi::Rect&,
                   const tessera::rendering::rhi::Color&) override {
        ++fills;
    }
    void fill_rounded_rect(const tessera::rendering::rhi::Rect&,
                           const tessera::rendering::rhi::Color&, float) override {
        ++fills;
    }
    int fills = 0;
};

// One frame the way a window driver runs it; returns whether the frame was due.
bool run_frame(tessera::app::AppHost& host) {
    const tessera::app::HostFrame frame = host.begin_frame(kStep);
    NullSink sink;
    (void)host.paint(sink);
    host.end_frame();
    return frame.frame_due;
}

} // namespace

int main() {
    Node root(1);
    root.set_element_kind("View");
    root.set_inline_style_text("width", "100%");
    root.set_inline_style_text("height", "100%");
    auto scroll = std::make_unique<Node>(2);
    scroll->set_element_kind("Scroll");
    scroll->set_inline_style_text("width", "100px");
    scroll->set_inline_style_text("height", "200px");
    auto tall = std::make_unique<Node>(3);
    tall->set_element_kind("View");
    tall->set_inline_style_text("width", "100px");
    tall->set_inline_style_text("height", "1000px");
    scroll->add_child(std::move(tall));
    Node& scroller = root.add_child(std::move(scroll));
    // Generated code and the harness mark a container scrollable; layout then reports its content.
    scroller.set_scrollable_y(true);

    auto sheet = tessera::ui::style::compile_stylesheet("");
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    tessera::app::HostConfig config;
    config.width = 320.0f;
    config.height = 240.0f;
    tessera::app::AppHost host(root, std::move(sheet), loop, config);

    tessera::ui::InputRouter router;
    host.attach_input_router(router);
    if (!expect(router.wheel_smoothing(), "attaching the router turns smoothing on")) {
        return 1;
    }

    // Settle the first layout and paint.
    for (int i = 0; i < 3; ++i) {
        (void)run_frame(host);
    }
    if (!expect(scroller.scrollable_y() && tessera::ui::max_scroll_y(scroller) > 0.0f,
                "the Scroll element overflows and scrolls")) {
        return 2;
    }
    // Nothing is moving: the window is idle.
    if (!expect(!run_frame(host), "an idle scene has no frame due")) {
        return 3;
    }

    // One wheel notch over the scroller.
    tessera::ui::InputEvent wheel;
    wheel.type = tessera::ui::InputEventType::Wheel;
    wheel.x = 10.0f;
    wheel.y = 10.0f;
    wheel.dy = 1.0f;
    (void)router.dispatch(root, wheel);
    if (!expect(std::abs(scroller.scroll_y()) < 0.01f, "the offset does not jump on the event") ||
        !expect(scroller.scroll_animation_active(), "a smooth move is pending")) {
        return 4;
    }

    float previous = 0.0f;
    bool monotonic = true;
    bool due_while_moving = true;
    std::size_t frames = 0;
    while (scroller.scroll_animation_active() && frames < 120) {
        due_while_moving = run_frame(host) && due_while_moving;
        monotonic = monotonic && scroller.scroll_y() >= previous;
        previous = scroller.scroll_y();
        ++frames;
    }
    if (!expect(due_while_moving, "every frame of the move is due (the loop stays awake)") ||
        !expect(monotonic, "the host moves the offset forward each frame") ||
        !expect(std::abs(scroller.scroll_y() - 100.0f) < 0.01f,
                "the move lands on one 100 px step") ||
        !expect(frames > 1 && frames <= 20, "within the 0.3 s cap")) {
        return 5;
    }

    // The thumb holds, fades, and then the window is idle again.
    std::size_t visible_frames = 0;
    while (scroller.scrollbar_alpha() > 0.0f && visible_frames < 200) {
        (void)run_frame(host);
        ++visible_frames;
    }
    const double visible_seconds = static_cast<double>(visible_frames) * kStep;
    if (!expect(scroller.scrollbar_alpha() == 0.0f, "the thumb ends hidden") ||
        !expect(visible_seconds > 0.6 && visible_seconds < 1.1,
                "after about 0.95 s from the move")) {
        return 6;
    }
    (void)run_frame(host); // the frame that paints the hidden state
    if (!expect(!run_frame(host), "after the fade the loop returns to zero frames")) {
        return 7;
    }
    tessera::testing::out() << "app_host_scroll: ok\n";
    return 0;
}

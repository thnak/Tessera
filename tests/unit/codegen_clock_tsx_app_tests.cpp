// SPDX-License-Identifier: MIT
//
// The library `Timer` in an app with no timer wiring (ADR-104 follow-up 3, issue #1611): the
// composition root (`TestApp`, the deterministic twin of a window's device group) provides the
// `TimerHost` itself, so the generated component mounts with the app's own services and ticks on
// the app's loop. A paused Timer and an app with no timers present nothing while time passes.

#include "Timer.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <string>
#include <string_view>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void collect(const ui::Node& node, std::string& out) {
    if (const auto& paint = node.paint_data(); paint && !paint->text.empty()) {
        out += (out.empty() ? "" : "|") + paint->text;
    }
    for (const auto& child : node.children()) {
        collect(*child, out);
    }
}

std::string texts(const ui::Node& node) {
    std::string out;
    collect(node, out);
    return out;
}

void check_has(const std::string& text, std::string_view part, std::string_view message) {
    check(text.find(part) != std::string::npos,
          std::string(message) + " (wanted " + std::string(part) + " in " + text + ")");
}

// An app whose only wiring is mounting the Timer with the app's own services.
class TimerApp final : public tessera::testing::TestApp {
public:
    explicit TimerApp(bool running)
        : running_(running) {}

    void build_scene() override {
        timer_host().set_epoch_offset_ms(1'796'726'100'000.0); // as a window group anchors it
        timer.prop_label_ = "Elapsed";
        timer.prop_running_ = running_;
        timer.prop_elapsed_ = running_ ? 0 : 42;
        timer.prop_startedAt_ = timer_host().now_ms() - 5'000.0;
        check(prepare().has_value(), "the app's services freeze");
        mount(timer, *services());
    }

    demo::Timer timer;

private:
    bool running_;
};

void test_timer_ticks_with_no_wiring() {
    TimerApp app(true);
    app.build();
    check_has(texts(app.root()), "00|:|05", "the Timer read the app clock at mount");
    check(app.timers().size() == 1, "its tick is one deadline on the app's timer queue");
    const std::size_t before = app.frames_painted();
    // Half a period past each deadline, so the fixed-step accumulation never lands on its edge.
    app.advance(1.5);
    check_has(texts(app.root()), "00|:|06", "the app loop fired the tick");
    check(app.frames_painted() > before, "the tick painted a frame");
    app.advance(2.0);
    check_has(texts(app.root()), "00|:|08", "and keeps ticking");
}

void test_paused_timer_idles() {
    TimerApp app(false);
    app.build();
    app.settle_frame();
    check_has(texts(app.root()), "00|:|42", "a paused Timer shows elapsed");
    check(app.timers().size() == 0, "and schedules no deadline");
    const std::size_t before = app.frames_painted();
    app.advance(10.0);
    check(app.frames_painted() == before, "ten seconds pass with zero presents");
}

void test_static_app_idles() {
    tessera::testing::TestApp app;
    app.build();
    const std::size_t before = app.frames_painted();
    app.advance(10.0);
    check(app.timers().size() == 0, "an app without timers schedules nothing");
    check(app.frames_painted() == before, "and presents nothing while time passes");
}

} // namespace

int main() {
    test_timer_ticks_with_no_wiring();
    test_paused_timer_idles();
    test_static_app_idles();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen clock tsx app tests passed\n";
    return 0;
}

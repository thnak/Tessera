// SPDX-License-Identifier: MIT
//
// Window-driver idle and present policy (docs/design/game-loop.md section 9): park on the pacer
// deadline, never sleep past it, and present only frames whose damage plan has regions. Deadlines
// are driven through FramePacer's explicit `now`, so there is no wall clock and no sleep here.

#include "tessera/app/host.hpp"
#include "tessera/app/idle_policy.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/frame_pacer.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>

namespace {

using tessera::app::HostConfig;
using tessera::app::HostFrame;
using tessera::app::idle_wait_seconds;
using tessera::app::idle_wait_settled_seconds;
using tessera::app::idle_wait_with_timer_seconds;
using tessera::app::kMaxIdleWaitSeconds;
using tessera::app::LiveRecreateBudget;
using tessera::app::pacer_wait_seconds;
using tessera::app::present_needs_repaint;
using tessera::app::should_present;
using tessera::app::viewport_has_area;
using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::runtime::FramePacer;
using tessera::runtime::FramePacerConfig;
using tessera::runtime::ManualClock;
using tessera::runtime::PaceDecision;
using tessera::runtime::RuntimeLoop;
using tessera::runtime::RuntimeTick;
using tessera::ui::Dirty;
using tessera::ui::Node;
using tessera::ui::PaintData;
using tessera::ui::PaintKind;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::TextDraw;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_idle: " << message << "\n";
    }
    return condition;
}

bool near(double lhs, double rhs) {
    return std::fabs(lhs - rhs) <= 1.0e-9;
}
PaintData text_payload(std::string text) {
    PaintData data;
    data.kind = PaintKind::Text;
    data.text = std::move(text);
    return data;
}

// Counts painted commands so the model can assert zero painting after the scene settles.
class CountingSink final : public PaintSink {
public:
    void fill_rect(const Rect& /*rect*/, const Color& /*color*/) override {
        ++fills;
    }
    void fill_rounded_rect(const Rect& /*rect*/, const Color& /*color*/,
                           float /*radius*/) override {
        ++fills;
    }
    void draw_text(const TextDraw& /*run*/) override {
        ++texts;
    }

    int fills = 0;
    int texts = 0;
};

// --- 8. The settled join: every wake source joins by deadline, not by clamp -------------------
// The timer join above was the first; the caret flip and the activity poll complete the set. A
// caret due in 0.3 s shortens even a capped pacer park to that flip, a due caret asks for no
// park, and with no extra wake (infinite prompt wait, no guard) and no deadline the park is
// infinite (the settled backend wait) rather than the 250 ms clamp: the clamp is only the
// driver's fallback for backends without an unbounded wait or an explicit max_wait ceiling.
// A held ActivityGuard keeps its own poll ceiling on top of the joined deadlines.
void settled_join_cases() {
    FramePacer capped(FramePacerConfig{60.0});
    capped.present(0.0);
    const PaceDecision waiting = capped.ready(0.0); // one interval out
    const double interval = capped.interval_seconds();
    if (!expect(near(idle_wait_settled_seconds(waiting, tessera::runtime::kNoDeadline,
                                               tessera::runtime::kNoDeadline, false),
                     interval),
                "no extra wake: the pacer deadline is the park") ||
        !expect(
            near(idle_wait_settled_seconds(waiting, tessera::runtime::kNoDeadline, 0.005, false),
                 0.005),
            "a nearer caret flip wins over the pacer deadline")) {
        std::exit(30);
    }
    if (!expect(idle_wait_settled_seconds(waiting, tessera::runtime::kNoDeadline, 0.0, false) ==
                    0.0,
                "a due caret asks for no park")) {
        std::exit(31);
    }

    FramePacer uncapped(FramePacerConfig{0.0});
    const PaceDecision due = uncapped.ready(10.0);
    if (!expect(std::isinf(idle_wait_settled_seconds(due, tessera::runtime::kNoDeadline,
                                                     tessera::runtime::kNoDeadline, false)),
                "a settled uncapped app has no deadline: park indefinitely") ||
        !expect(idle_wait_settled_seconds(due, 0.0, tessera::runtime::kNoDeadline, false) == 0.0,
                "a due timer still asks for no park") ||
        !expect(near(idle_wait_settled_seconds(due, 0.005, tessera::runtime::kNoDeadline, false),
                     0.005),
                "a near timer joins as its exact deadline") ||
        !expect(
            near(idle_wait_settled_seconds(due, tessera::runtime::kNoDeadline, 5.0, false), 5.0),
            "a far caret flip joins as its exact deadline, not a poll") ||
        !expect(near(idle_wait_settled_seconds(due, tessera::runtime::kNoDeadline,
                                               tessera::runtime::kNoDeadline, false,
                                               kMaxIdleWaitSeconds),
                     kMaxIdleWaitSeconds),
                "an explicit ceiling still caps the settled park")) {
        std::exit(32);
    }

    auto guarded = [&](double prompt) {
        return idle_wait_settled_seconds(due, tessera::runtime::kNoDeadline, prompt, true);
    };
    if (!expect(near(guarded(tessera::runtime::kNoDeadline), tessera::app::kActivityPollSeconds),
                "a held guard keeps the activity poll when nothing else is due") ||
        !expect(near(guarded(0.5), tessera::app::kActivityPollSeconds),
                "a far caret flip does not lengthen the guard poll") ||
        !expect(guarded(0.0) == 0.0, "a due caret still asks for no park under a guard")) {
        std::exit(33);
    }
    tessera::testing::out() << "app_idle: settled join ok\n";
}

} // namespace

int main() {
    // A host frame that drew nothing and asked for another waits one interval, never zero.
    static_assert(tessera::app::unpresented_wait_seconds(0.01) == 0.01);
    static_assert(tessera::app::unpresented_wait_seconds(0.0) ==
                  tessera::app::kUnpresentedFrameWaitSeconds);
    // --- 1. Uncapped pacing: a present is due immediately, so a present iteration idles nothing,
    //        while a settled scene still parks for the clamp instead of polling. ----------------
    {
        FramePacer uncapped(FramePacerConfig{0.0});
        const PaceDecision decision = uncapped.ready(10.0);
        if (!expect(decision.render_now, "uncapped pacing always has a frame due") ||
            !expect(pacer_wait_seconds(decision) == 0.0, "a due frame does not idle") ||
            !expect(near(idle_wait_seconds(decision), kMaxIdleWaitSeconds),
                    "a settled uncapped scene parks for the clamp") ||
            !expect(near(idle_wait_seconds(decision, 0.05), 0.05), "the clamp is adjustable")) {
            return 1;
        }
    }

    // --- 2. A capped pacer schedules the next deadline exactly one interval out ----------------
    {
        FramePacer pacer(FramePacerConfig{60.0});
        pacer.present(0.0);
        const double interval = pacer.interval_seconds();
        if (!expect(near(interval, 1.0 / 60.0), "60 fps caps the interval at 1/60 s")) {
            return 2;
        }

        const PaceDecision at_present = pacer.ready(0.0);
        if (!expect(!at_present.render_now, "the next frame is not due at the present instant") ||
            !expect(near(at_present.wait_seconds, interval),
                    "the pacer reports the full interval") ||
            !expect(near(pacer_wait_seconds(at_present), interval),
                    "the idle budget is the deadline") ||
            !expect(near(idle_wait_seconds(at_present), interval),
                    "a settled capped scene waits for its deadline")) {
            return 3;
        }

        const double half = interval * 0.5;
        const PaceDecision mid = pacer.ready(half);
        if (!expect(near(pacer_wait_seconds(mid), half), "the budget shrinks with elapsed time") ||
            !expect(!mid.render_now, "mid-interval is not due")) {
            return 4;
        }

        // Never sleep past the deadline: the budget can only shorten the remaining time.
        const PaceDecision at_deadline = pacer.ready(interval);
        if (!expect(at_deadline.render_now, "the deadline makes the frame due") ||
            !expect(pacer_wait_seconds(at_deadline) == 0.0, "a due frame never sleeps") ||
            !expect(near(idle_wait_seconds(at_deadline), kMaxIdleWaitSeconds),
                    "after the deadline a settled scene parks for the clamp")) {
            return 5;
        }

        const PaceDecision late = pacer.ready(interval * 3.0);
        if (!expect(late.render_now && late.late, "a missed deadline stays due") ||
            !expect(pacer_wait_seconds(late) == 0.0, "a late frame does not sleep further")) {
            return 6;
        }
    }

    // --- 3. The clamp bounds a long deadline and rejects degenerate budgets --------------------
    {
        FramePacer slow(FramePacerConfig{1.0});
        slow.present(0.0); // the next deadline is one second out
        const PaceDecision decision = slow.ready(0.0);
        if (!expect(near(pacer_wait_seconds(decision, 0.05), 0.05), "a long deadline is clamped") ||
            !expect(near(idle_wait_seconds(decision, 0.05), 0.05), "the idle clamp applies too") ||
            !expect(pacer_wait_seconds(decision, -1.0) == 0.0,
                    "a negative clamp degrades to zero") ||
            !expect(idle_wait_seconds(decision, 0.0) == 0.0, "a zero clamp degrades to zero")) {
            return 7;
        }
        const PaceDecision nan_wait{
            .wait_seconds = std::nan(""), .render_now = false, .late = false};
        const PaceDecision infinite_wait{
            .wait_seconds = HUGE_VAL, .render_now = false, .late = false};

        if (!expect(pacer_wait_seconds(nan_wait) == 0.0, "a non-finite wait is dropped") ||
            !expect(near(pacer_wait_seconds(infinite_wait), kMaxIdleWaitSeconds),
                    "an infinite wait is clamped")) {
            return 8;
        }
    }

    // --- 4. Present only changed frames; the forced CI path is the exception -------------------
    {
        if (!expect(!should_present(false, false, false), "a clean frame is not presented") ||
            !expect(!should_present(false, true, false), "a stale damage flag does not present") ||
            !expect(!should_present(true, false, false), "a due frame without damage is skipped") ||
            !expect(should_present(true, true, false), "a due damaged frame is presented") ||
            !expect(should_present(false, false, true), "forced frames paint a clean scene") ||
            !expect(should_present(true, true, true), "forcing keeps a damaged frame")) {
            return 9;
        }
    }

    // --- 5. A settled scene: every iteration parks a positive, bounded time and presents nothing
    {
        FramePacer pacer(FramePacerConfig{60.0});
        pacer.present(0.0);
        double now = 0.0;
        double total_idle = 0.0;
        int presents = 0;
        for (int iteration = 0; iteration < 240; ++iteration) {
            const PaceDecision decision = pacer.ready(now);
            const double wait = idle_wait_seconds(decision);
            if (!expect(wait > 0.0 && wait <= kMaxIdleWaitSeconds,
                        "an idle iteration never spins and never exceeds the clamp")) {
                return 10;
            }
            if (!decision.render_now &&
                !expect(wait <= decision.wait_seconds,
                        "an idle iteration never sleeps past the deadline")) {
                return 10;
            }
            if (should_present(false, false, false)) {
                ++presents;
            }
            now += wait;
            total_idle += wait;
        }
        if (!expect(presents == 0, "a settled scene presents nothing") ||
            !expect(total_idle > 0.5, "the model actually idled through the script")) {
            return 11;
        }

        // One changed frame presents exactly once, then the scene settles again.
        if (!expect(should_present(true, true, false), "the changed frame is due")) {
            return 12;
        }
        ++presents;
        for (int iteration = 0; iteration < 120; ++iteration) {
            if (!expect(!should_present(false, false, false), "the settled scene stays clean")) {
                return 12;
            }
        }
        if (!expect(presents == 1, "exactly one present for one change")) {
            return 13;
        }
    }

    // --- 6. The policy drives real host damage: the first frame presents, a settled scene does no
    //        further paint/present work, and one label change is exactly one more frame. ---------
    {
        Node root(1);
        auto label_ptr = std::make_unique<Node>(2);
        Node& label = root.add_child(std::move(label_ptr));
        label.set_element_kind("Text");
        label.set_paint_data(text_payload("static"));

        ManualClock clock;
        RuntimeLoop loop(clock);
        loop.mark_render_dirty();
        HostConfig config;
        config.width = 200.0f;
        config.height = 120.0f;
        tessera::app::AppHost host(
            root, tessera::ui::style::compile_stylesheet("Text { font-size: 12px; }"), loop,
            config);
        FramePacer pacer(FramePacerConfig{60.0});

        int paints = 0;
        int presents = 0;
        // One iteration of the driver's decision sequence: dirty scan -> tick -> pacer gate ->
        // host frame -> present-or-end_frame. The window driver's idle and retry paths add only the
        // platform wait, which this model skips.
        const auto drive = [&](bool force) {
            if (root.subtree_dirty() != Dirty::Clean || root.dirty() != Dirty::Clean) {
                loop.mark_render_dirty();
            }
            const RuntimeTick tick = loop.tick();
            if (!tick.should_render || !pacer.ready(clock.now_seconds()).render_now) {
                return;
            }
            const HostFrame frame = host.begin_frame(1.0 / 60.0, tick.alpha);
            const bool damage = !frame.render.redraw_plan.scissors.empty();
            if (!should_present(frame.frame_due, damage, force)) {
                host.end_frame();
                loop.clear_render_dirty();
                return;
            }
            CountingSink sink;
            (void)host.paint(sink);
            if (sink.fills + sink.texts > 0) {
                ++paints;
            }
            host.end_frame();
            loop.clear_render_dirty();
            pacer.present(clock.now_seconds());
            ++presents;
        };

        drive(false);
        if (!expect(presents == 1 && paints == 1, "the first frame is painted and presented")) {
            return 14;
        }
        for (int iteration = 0; iteration < 60; ++iteration) {
            clock.advance(1.0 / 60.0);
            drive(false);
        }
        if (!expect(presents == 1, "a settled scene presents nothing") ||
            !expect(paints == 1, "a settled scene paints nothing")) {
            return 15;
        }

        label.set_paint_data(text_payload("changed"));
        clock.advance(1.0 / 60.0);
        drive(false);
        if (!expect(presents == 2 && paints == 2, "one change is exactly one painted present")) {
            return 16;
        }
        for (int iteration = 0; iteration < 60; ++iteration) {
            clock.advance(1.0 / 60.0);
            drive(false);
        }
        if (!expect(presents == 2 && paints == 2, "the scene settles again")) {
            return 17;
        }
    }

    // A present that dropped the frame (out of date), or a suboptimal one for a window of another
    // size, leaves a stale image on screen and must be redrawn; a suboptimal one at the right size
    // and a minimized (zero-sized) window must not ask for a frame, so the idle rule holds.
    if (!expect(present_needs_repaint(true, false, 800, 600, 800, 600),
                "an out-of-date present always needs a repaint") ||
        !expect(present_needs_repaint(false, true, 800, 600, 1024, 600),
                "a suboptimal present at another width needs a repaint") ||
        !expect(present_needs_repaint(false, true, 800, 600, 800, 700),
                "a suboptimal present at another height needs a repaint") ||
        !expect(!present_needs_repaint(false, true, 800, 600, 800, 600),
                "a suboptimal present at the window size is only a hint") ||
        !expect(!present_needs_repaint(false, true, 800, 600, 0, 0),
                "a zero-sized window never asks for a frame") ||
        !expect(!present_needs_repaint(false, false, 800, 600, 1024, 768),
                "a successful present is never stale")) {
        return 18;
    }

    // A live drag may recreate the swapchain in a burst, then only at the sustained rate.
    {
        LiveRecreateBudget budget;
        bool burst_ok = true;
        for (int i = 0; i < 12; ++i) {
            burst_ok = burst_ok && budget.take(1.0, 6.0, 12.0);
        }
        if (!expect(burst_ok, "a fresh budget allows the whole burst") ||
            !expect(!budget.take(1.0, 6.0, 12.0), "an empty budget refuses") ||
            !expect(!budget.take(1.1, 6.0, 12.0), "0.1 s refills less than one token") ||
            !expect(budget.take(1.2, 6.0, 12.0), "a token is back after one sustained interval") ||
            !expect(!budget.take(1.2, 6.0, 12.0), "and it is spent") ||
            !expect(!budget.take(0.5, 6.0, 12.0), "time going backwards refills nothing")) {
            return 20;
        }
        // A long pause refills to the burst and no further.
        int taken = 0;
        for (int i = 0; i < 20; ++i) {
            taken += budget.take(100.0, 6.0, 12.0) ? 1 : 0;
        }
        if (!expect(taken == 12, "a long idle refills to the burst only")) {
            return 21;
        }
    }

    // A window needs a pixel in every dimension, physical and logical, to be a frame target.
    if (!expect(viewport_has_area(1, 1, 1, 1), "a one pixel window has an area") ||
        !expect(!viewport_has_area(0, 0, 0, 0), "a 0x0 window has no area") ||
        !expect(!viewport_has_area(0, 200, 0, 200), "a zero width has no area") ||
        !expect(!viewport_has_area(200, 0, 200, 0), "a zero height has no area") ||
        !expect(!viewport_has_area(1, 1, 0, 1), "a zero logical width has no area") ||
        !expect(!viewport_has_area(1, 1, 1, 0), "a zero logical height has no area") ||
        !expect(viewport_has_area(65535, 65535, 65535, 65535), "a huge window has an area")) {
        return 19;
    }

    // --- 7. The settled park joins the timer deadline (issues #1292/#1293) ---------------------
    // The single-window driver parked only on the pacer deadline (up to the 250 ms clamp), so a
    // periodic timer due sooner was noticed late -- and, under fast mouse input on a cold first
    // run, only when an input event happened to wake the loop, delivering the accumulated periods
    // late and in a burst while the driven counters ran ahead of wall time. The park budget must
    // be the nearer deadline: a timer inside the clamp shortens it, a due timer asks for no park,
    // and no timer (`kNoDeadline`) leaves the pacer budget untouched.
    {
        FramePacer uncapped(FramePacerConfig{0.0});
        const PaceDecision due = uncapped.ready(10.0);
        if (!expect(near(idle_wait_with_timer_seconds(due, 0.1), 0.1),
                    "a timer inside the clamp shortens a settled park") ||
            !expect(idle_wait_with_timer_seconds(due, 0.0) == 0.0,
                    "a due timer asks for no park") ||
            !expect(near(idle_wait_with_timer_seconds(due, tessera::runtime::kNoDeadline),
                         kMaxIdleWaitSeconds),
                    "no timer leaves the pacer park untouched") ||
            !expect(near(idle_wait_with_timer_seconds(due, 5.0), kMaxIdleWaitSeconds),
                    "a far timer is clamped like the pacer deadline")) {
            return 21;
        }
        FramePacer capped(FramePacerConfig{60.0});
        capped.present(0.0);
        const PaceDecision waiting = capped.ready(0.0); // one interval out
        const double interval = capped.interval_seconds();
        if (!expect(near(idle_wait_with_timer_seconds(waiting, 0.1), interval),
                    "a nearer pacer deadline still wins over a later timer") ||
            !expect(near(idle_wait_with_timer_seconds(waiting, interval * 0.5), interval * 0.5),
                    "a nearer timer wins over the pacer deadline")) {
            return 22;
        }
    }

    settled_join_cases();

    tessera::testing::out() << "app_idle: ok\n";
    return 0;
}

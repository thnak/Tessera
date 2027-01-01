// SPDX-License-Identifier: MIT
//
// Issue #1852: drive a WindowHost from an app-owned event loop. `run()` is a loop of one bounded
// iteration; this seam exposes that iteration (`run_once`/`pump`), the deadline a host loop must
// sleep for (`next_wait_seconds`) and the OS handle a host loop waits on (`wake_handle`).
//
// The acceptance asserted here is the one the issue names, not a proxy:
//
//   * **zero presents while idle** - after the startup frame settles, repeated `run_once` polls
//     present nothing and a settled host reports a positive wait, so a static scene costs no GPU
//     work in the app's loop either.
//   * **a timer wake** - a due surface timer (the runtime `TimerQueue`) fires through `run_once`
//     and asks for no wait beforehand.
//   * **an async completion wake** - a completion posted on another queue runs on the next
//     `run_once`, and the host exposes the platform's wake handle the post signals.
//   * **the deadline under a ManualClock** - the behavior deadline hook (issue #1890) is read on
//     the injected `ManualClock`, so the exposed wait and the due-edge tick are exact rather than
//     wall-clock dependent.
//
// A lane with no window backend or presentation surface prints `skipped`, which the CTest entry
// turns into a skip rather than a pass: this behaviour needs a real presenting window to mean
// anything.

#include "tessera/app/window.hpp"
#include "tessera/app/window_device.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/appfw/timer_host.hpp"
#include "tessera/hal/platform.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

using tessera::app::WindowHost;
using tessera::app::WindowOptions;
using tessera::runtime::CompletionPriority;
using tessera::runtime::CompletionQueue;
using tessera::runtime::ManualClock;
using tessera::ui::Node;
using tessera::ui::PaintData;
using tessera::ui::style::compile_stylesheet;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_pump: " << message << "\n";
    }
    return condition;
}

std::unique_ptr<Node> make_root() {
    auto root = std::make_unique<Node>(1);
    auto label = std::make_unique<Node>(2);
    label->set_element_kind("Text");
    PaintData data;
    data.kind = tessera::ui::PaintKind::Text;
    data.text = "Host-driven loop";
    label->set_paint_data(std::move(data));
    root->add_child(std::move(label));
    return root;
}

// A present can legitimately need more than one iteration: a frame slot may still hold GPU work
// in flight (the driver skips it instead of waiting, ADR-021). `run_once` is the same iteration, so
// the retry is the caller's loop, exactly as a real host loop would run it.
bool pump_until_presented(WindowHost& host) {
    constexpr int kMaxAttempts = 200;
    for (int attempt = 0; attempt < kMaxAttempts; ++attempt) {
        if (host.run_once(0.0)) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

// The behavior deadline hook only reads the ManualClock; the frame tick hook disarms the deadline
// so one due edge is observed once.
struct BehaviorDeadline {
    double at_seconds = 0.0;
    int ticks = 0;
    Node* changes = nullptr; // a tick gives this Text new words
};

double behavior_deadline(void* user) {
    BehaviorDeadline& deadline = *static_cast<BehaviorDeadline*>(user);
    return deadline.at_seconds;
}

void frame_tick(void* user, double) {
    BehaviorDeadline& deadline = *static_cast<BehaviorDeadline*>(user);
    ++deadline.ticks;
    deadline.at_seconds = std::numeric_limits<double>::infinity();
    if (deadline.changes != nullptr) {
        PaintData data;
        data.kind = tessera::ui::PaintKind::Text;
        data.text = "Tick " + std::to_string(deadline.ticks);
        deadline.changes->set_paint_data(std::move(data));
    }
}

// A frame hook runs where input does: after the iteration's tick was taken.
struct LateChange {
    Node* armed = nullptr; // the next hook call gives this Text new words
};

void change_once(void* user) {
    LateChange& change = *static_cast<LateChange*>(user);
    if (change.armed != nullptr) {
        PaintData data;
        data.kind = tessera::ui::PaintKind::Text;
        data.text = "Changed after the tick";
        change.armed->set_paint_data(std::move(data));
        change.armed = nullptr;
    }
}

// The group form (#1852): a multi-window or tray app drives `WindowDevice::run_once`, not one
// host. The same acceptance applies - a due timer fires, a settled group presents nothing, and the
// group exposes the platform's wake handle - plus the rule that an iteration is never a second
// driver beside a blocking run.
int group_loop_checks() {
    tessera::app::WindowDeviceOptions device;
    device.font_path = TESSERA_TEST_FONT;
    device.blocking_font_load = true;
    tessera::app::WindowDevice group(device);
    if (!group.available()) {
        return 0; // the caller skips on no device/surface
    }
    const tessera::hal::WakeHandle exposed = group.wake_handle();
    const tessera::hal::WakeHandle platform_handle = group.platform()->wake_handle();
    if (!expect(exposed.fd == platform_handle.fd && exposed.os_event == platform_handle.os_event,
                "the group wake_handle() is the platform's handle")) {
        return 20;
    }
    tessera::appfw::TimerSlot slot;
    int fired = 0;
    if (!expect(group.timer_host().arm_timeout(slot, 0.0, [&fired] { ++fired; }),
                "a zero-delay group timer arms") ||
        !expect(group.next_wait_seconds() == 0.0, "a due group timer asks for a poll")) {
        return 21;
    }
    (void)group.run_once(0.0);
    if (!expect(fired == 1, "the due timer fired through group run_once")) {
        return 22;
    }
    group.timer_host().disarm(slot);

    WindowOptions options;
    options.title = "Tessera group loop";
    options.width = 320;
    options.height = 200;
    options.visible = true;
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;
    auto group_root = make_root();
    WindowHost member(*group_root, compile_stylesheet("Text { font-size: 16px; }"), options, group);
    if (!member.available()) {
        return 0; // the caller skips on no surface
    }
    // The startup frame may need more than one iteration (the first marks the scene dirty after
    // its tick), exactly as `run()`'s first iterations do.
    bool presented = false;
    for (int attempt = 0; attempt < 200 && !presented; ++attempt) {
        presented = group.run_once(0.0);
    }
    if (!expect(presented, "the group loop presents the startup frame")) {
        return 23;
    }
    for (int iteration = 0; iteration < 4; ++iteration) {
        (void)group.run_once(0.0);
    }
    const std::uint32_t before = member.stats().presented;
    for (int iteration = 0; iteration < 8; ++iteration) {
        if (!expect(!group.run_once(0.0), "a settled group iteration presents nothing")) {
            return 24;
        }
    }
    if (!expect(member.stats().presented == before,
                "eight settled group iterations presented no frame")) {
        return 25;
    }

    // An iteration is refused while a blocking run owns the platform. A window-less group is used
    // so the run is bounded by a timer's `request_stop()` rather than by a frame that may not be
    // due; the callback runs on the group thread during the run, so no thread is needed.
    tessera::app::WindowDevice bare(device);
    int calls = 0;
    int denied = 0;
    tessera::appfw::TimerSlot inside;
    if (!expect(bare.timer_host().arm_timeout(inside, 0.0,
                                              [&] {
                                                  ++calls;
                                                  denied += bare.run_once(0.0) ? 0 : 1;
                                                  bare.request_stop();
                                              }),
                "the in-run timer arms")) {
        return 26;
    }
    const tessera::app::WindowDevice::RunStats inside_stats = bare.run_windows(0);
    bare.timer_host().disarm(inside);
    if (!expect(calls >= 1, "the in-run timer fired during run_windows") ||
        !expect(denied == calls, "run_once is refused while a blocking run owns the platform") ||
        !expect(inside_stats.stopped, "the timer's request_stop ended the run") ||
        !expect(!bare.run_once(0.0), "run_once is available again after the run")) {
        return 27;
    }
    return 0;
}

} // namespace

// A delayed animation asks for a frame on every tick and damages nothing. Such a frame never
// advances the pacer, so the host must ask for a real wait: zero spun the loop (a running window
// ran host frames back to back) and an endless one left the request unanswered.
bool check_a_frame_with_nothing_to_show_is_paced() {
    auto root = make_root();
    WindowOptions options;
    options.title = "Tessera unpresented pacing";
    options.width = 320;
    options.height = 200;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;
    options.runtime.adaptive_quality = false;
    WindowHost host(
        *root,
        compile_stylesheet("@keyframes fade { from { opacity: 0.5; } to { opacity: 1; } }\n"
                           "Text { font-size: 16px; animation: fade 1s 60s; }"),
        options);
    if (!host.available()) {
        return true;
    }
    if (!expect(pump_until_presented(host), "the delayed scene presents once")) {
        return false;
    }
    for (int i = 0; i < 5; ++i) {
        (void)host.run_once(0.0);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    const double wait = host.next_wait_seconds();
    tessera::testing::out() << "app_window_pump: delayed animation wait " << wait << "\n";
    return expect(wait > 0.005, "a frame that drew nothing is paced, not spun");
}

int main() {
    if (!check_a_frame_with_nothing_to_show_is_paced()) {
        return 1;
    }
    ManualClock clock;
    // The queued completion must outlive the host: the host's destructor detaches it.
    CompletionQueue completions;

    auto root = make_root();
    WindowOptions options;
    options.title = "Tessera host-driven loop";
    options.width = 320;
    options.height = 200;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;
    // The only clock this seam can inject: the caret and behavior deadlines. Frame dt and pacing
    // stay on the steady clock, as they do for run().
    options.clock = &clock;
    WindowHost host(*root, compile_stylesheet("Text { font-size: 16px; }"), options);
    if (!host.available()) {
        tessera::testing::out()
            << "app_window_pump: skipped (no window backend or presentation surface)\n";
        return 0;
    }

    // The host exposes the process platform's wake handle for an app loop to add to its wait set.
    const tessera::hal::WakeHandle own = host.wake_handle();
    const tessera::hal::WakeHandle platform_handle = host.platform()->wake_handle();
    if (!expect(own.fd == platform_handle.fd && own.os_event == platform_handle.os_event,
                "wake_handle() is the platform's handle")) {
        return 1;
    }

    // 1. Startup is a frame cause, exactly as for run(): the first iteration presents.
    if (!expect(pump_until_presented(host), "the first run_once presents a startup frame")) {
        return 2;
    }
    if (!expect(host.stats().frames >= 1 && host.stats().presented >= 1,
                "the startup iteration painted and presented")) {
        return 3;
    }

    // 2. Settle, then prove an idle host still presents nothing through the app's loop.
    for (int iteration = 0; iteration < 5; ++iteration) {
        (void)host.run_once(0.0);
    }
    const std::uint32_t presented_before = host.stats().presented;
    for (int iteration = 0; iteration < 8; ++iteration) {
        if (!expect(!host.run_once(0.0), "an idle run_once presents nothing")) {
            return 4;
        }
    }
    if (!expect(!host.pump(), "pump() is a poll and presents nothing when idle") ||
        !expect(host.stats().presented == presented_before,
                "eight idle iterations presented no frame") ||
        !expect(host.next_wait_seconds() > 0.0,
                "a settled host reports a positive wait instead of asking for a tick")) {
        return 5;
    }

    // What input dirties after the tick must not park run(): it is presented straight away, not by
    // whatever wakes the loop next. A timer makes the change, a much later one looks and stops.
    {
        tessera::appfw::TimerHost* run_timers = host.services().find<tessera::appfw::TimerHost>();
        if (!expect(run_timers != nullptr, "the window scope provides its surface TimerHost")) {
            return 14;
        }
        LateChange change;
        host.set_frame_hook(&change_once, &change);
        tessera::appfw::TimerSlot make;
        tessera::appfw::TimerSlot look;
        std::uint32_t at_change = 0;
        std::uint32_t before_look = 0;
        const bool armed = run_timers->arm_timeout(make, 300.0, [&] {
            at_change = host.stats().presented;
            change.armed = root->children().front().get();
        }) && run_timers->arm_timeout(look, 1500.0, [&] {
            before_look = host.stats().presented;
            host.platform()->stop();
        });
        if (!expect(armed, "the run timers arm")) {
            return 15;
        }
        (void)host.run(0);
        host.set_frame_hook(nullptr);
        if (!expect(before_look > at_change, "a change after the tick is presented at once")) {
            return 16;
        }
    }

    // 3. The exposed deadline is exact under the ManualClock: a behavior deadline 0.25 s out makes
    //    the wait 0.25 s, and the due edge ticks the behaviors exactly once.
    BehaviorDeadline behavior;
    behavior.at_seconds = clock.now_seconds() + 0.25;
    host.set_behavior_deadline_hook(&behavior_deadline, &behavior);
    host.set_frame_tick_hook(&frame_tick, &behavior);
    const double wait = host.next_wait_seconds();
    if (!expect(std::fabs(wait - 0.25) < 1.0e-9,
                "next_wait_seconds() exposes the behavior deadline under the ManualClock")) {
        return 6;
    }
    clock.advance(0.25);
    if (!expect(host.next_wait_seconds() == 0.0, "a due behavior deadline asks for a poll") ||
        !expect(!host.run_once(0.0),
                "a due behavior deadline with no visible change presents nothing") ||
        !expect(behavior.ticks == 1, "the due behavior deadline ticked once")) {
        return 7;
    }
    // What a due tick changed is in the frame of that same iteration. One iteration later is one
    // deadline later, so a video would show every second picture.
    behavior.changes = root->children().front().get();
    for (int step = 0; step < 3; ++step) {
        behavior.at_seconds = clock.now_seconds();
        if (!expect(host.run_once(0.0), "a due deadline's change presents at once")) {
            return 13;
        }
        (void)host.run_once(0.0);
    }
    host.set_behavior_deadline_hook(nullptr, nullptr);
    host.set_frame_tick_hook(nullptr, nullptr);

    // 4. A due runtime timer fires through the same iteration and asks for no wait beforehand.
    tessera::appfw::TimerHost* timers = host.services().find<tessera::appfw::TimerHost>();
    if (!expect(timers != nullptr, "the window scope provides its surface TimerHost")) {
        return 8;
    }
    tessera::appfw::TimerSlot slot;
    int fired = 0;
    if (!expect(timers->arm_timeout(slot, 0.0, [&fired] { ++fired; }), "a zero-delay timer arms") ||
        !expect(host.next_wait_seconds() == 0.0, "a due timer asks for a poll")) {
        return 9;
    }
    (void)host.run_once(0.0);
    if (!expect(fired == 1, "the due timer fired through run_once")) {
        return 10;
    }
    timers->disarm(slot);

    // 5. A posted async completion runs on the next iteration; its post is what signals the wake
    //    handle (the completion queue's wake is the platform's `wake()`). This is last because
    //    attaching a queue replaces the group's own loop queue (the documented behaviour).
    host.attach_completions(&completions);
    int ran = 0;
    if (!expect(completions.post(CompletionPriority::Visible, [&ran] { ++ran; }),
                "the completion queue accepts the post")) {
        return 11;
    }
    (void)host.run_once(0.0);
    if (!expect(ran == 1, "the posted completion ran through run_once")) {
        return 12;
    }

    const int group_result = group_loop_checks();
    if (group_result != 0) {
        return group_result;
    }

    tessera::testing::out() << "app_window_pump: ok (presented=" << host.stats().presented
                            << " idle_waits=" << host.stats().idle_waits << ")\n";
    return 0;
}

// SPDX-License-Identifier: MIT
//
// The library `Timer` and `Timestamp` ticking through `useNow` (issue #1611), end to end. Their
// generated bases are built at build time from packages/tessera-ui (codegen_clock_tsx_emit); this
// test mounts them against a `TimerHost` on a `ManualClock` and checks what the hook promises: the
// clock is read on mount and on every tick deadline, a paused or static component arms nothing (so
// the loop parks and presents nothing), a resumed one re-arms, and unmount leaves the queue empty.

#include "Timer.hpp"
#include "Timestamp.hpp"
#include "tessera/appfw/overlay_service.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/appfw/timer_host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/overlay/overlay.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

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

void check_has(const std::string& text, std::string_view part, std::string_view message) {
    if (text.find(part) == std::string::npos) {
        tessera::testing::err() << "FAIL: " << message << "\n  wanted: " << part
                                << "\n  in:     " << text << "\n";
        ++failures;
    }
}

// Every painted text under `node`, in tree order, joined with "|".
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

// The timer host, plus the overlay service the HoverCard inside Timestamp requires, plus the
// update scheduler the real host attaches so child prop writes land (a hand flush_update() on
// the parent alone never re-renders a scheduled child).
struct Rig {
    tessera::runtime::ManualClock clock;
    tessera::runtime::TimerQueue queue{8};
    tessera::appfw::TimerHost host{clock, queue};
    ui::Node overlay_root{800};
    ui::OverlayHost overlay_host{overlay_root};
    tessera::appfw::HostOverlayService overlays{overlay_host};
    tessera::appfw::ServiceContext services;
    ui::UpdateScheduler scheduler;

    explicit Rig(double start_seconds)
        : clock(start_seconds) {
        check(services.provide<tessera::appfw::TimerHost>(host).has_value(),
              "the host is provided");
        check(services.provide<tessera::appfw::OverlayService>(overlays).has_value(),
              "the overlay service is provided");
        check(services.freeze().has_value(), "the registry freezes");
    }

    // One loop tick: the clock moves, the due timers fire, and the scheduler flushes the
    // updates they (and the parents they re-render) queued - the host's frame order.
    void advance(double seconds) {
        clock.advance(seconds);
        queue.fire_due(clock.now_seconds());
        (void)scheduler.flush();
    }
};

void test_timer_ticks_pauses_and_resumes() {
    Rig rig(1000.0); // useNow reads 1'000'000 ms
    demo::Timer timer;
    timer.prop_label_ = "Elapsed";
    timer.prop_running_ = true;
    timer.prop_startedAt_ = 995'000.0; // 5 s ago on the app clock
    ui::Node root(900);
    timer.build(root);
    timer.attach_scheduler(rig.scheduler);
    timer.mount(rig.services);
    check(rig.queue.size() == 1, "a running timer arms one tick");
    check_has(texts(root), "00|:|05", "mount reads the clock: 5 s elapsed");

    rig.advance(1.0);
    timer.flush_update();
    check_has(texts(root), "00|:|06", "the tick deadline refreshed it");
    rig.advance(60.0);
    timer.flush_update();
    check_has(texts(root), "01|:|06", "missed periods fire once and read the clock, not a count");

    // The owner pauses: the run is banked in `elapsed` and the tick stops.
    timer.prop_running_ = false;
    timer.prop_elapsed_ = 66;
    timer.update();
    check(rig.queue.size() == 0, "a paused timer arms nothing, so the loop parks");
    rig.advance(30.0);
    timer.flush_update();
    check_has(texts(root), "01|:|06", "and it does not move");

    // Resume from now.
    timer.prop_running_ = true;
    timer.prop_startedAt_ = rig.host.now_ms();
    timer.update();
    check(rig.queue.size() == 1, "resuming re-arms the tick");
    rig.advance(2.0);
    timer.flush_update();
    check_has(texts(root), "01|:|08", "elapsed plus the new run");

    timer.unmount();
    check(rig.queue.size() == 0, "unmount cancels the tick");
}

void test_static_timer_arms_nothing() {
    Rig rig(5.0);
    demo::Timer timer;
    timer.prop_label_ = "Elapsed";
    timer.prop_elapsed_ = 3725;
    timer.prop_showHours_ = true;
    ui::Node root(900);
    timer.build(root);
    timer.attach_scheduler(rig.scheduler);
    timer.mount(rig.services);
    check(rig.queue.size() == 0, "an owner-driven timer schedules no deadline");
    check_has(texts(root), "01|:|02|:|05", "it shows elapsed as before");
    timer.unmount();
}

demo::Timestamp make_stamp(int date, int time) {
    demo::Timestamp stamp;
    stamp.prop_label_ = "Created";
    stamp.prop_date_ = date;
    stamp.prop_time_ = time;
    stamp.prop_relative_ = true;
    return stamp;
}

void test_timestamp_relative_time() {
    Rig rig(0.0);
    rig.host.set_epoch_offset_ms(1'796'726'100'000.0); // 2026-12-08 10:35 UTC
    demo::Timestamp stamp = make_stamp(20261208, 1030);
    ui::Node root(900);
    stamp.build(root);
    stamp.attach_scheduler(rig.scheduler);
    stamp.mount(rig.services);
    check(rig.queue.size() == 1, "a relative timestamp arms one 30 s tick");
    check_has(texts(root), "5 min ago", "five minutes after the stamp");
    rig.advance(29.0);
    check(rig.queue.size() == 1, "nothing fires before the deadline");
    rig.advance(3600.0);
    stamp.flush_update();
    check_has(texts(root), "1 h ago", "an hour later");
    rig.advance(2.0 * 86400.0);
    stamp.flush_update();
    check_has(texts(root), "2 d ago", "two days later");
    stamp.unmount();
    check(rig.queue.size() == 0, "unmount cancels the tick");
}

void test_timestamp_future_now_and_zone() {
    Rig rig(0.0);
    rig.host.set_epoch_offset_ms(1'796'726'100'000.0); // 2026-12-08 10:35 UTC
    demo::Timestamp ahead = make_stamp(20261208, 1100);
    ui::Node ahead_root(900);
    ahead.build(ahead_root);
    ahead.attach_scheduler(rig.scheduler);
    ahead.mount(rig.services);
    check_has(texts(ahead_root), "in 25 min", "a stamp ahead of the clock");
    ahead.unmount();

    demo::Timestamp local = make_stamp(20261208, 1135);
    local.prop_utcOffset_ = 60; // 11:35 at UTC+1 is 10:35 UTC
    ui::Node local_root(900);
    local.build(local_root);
    local.attach_scheduler(rig.scheduler);
    local.mount(rig.services);
    check_has(texts(local_root), "just now", "the offset maps local time to UTC");
    local.unmount();
}

void test_absolute_timestamp_arms_nothing() {
    Rig rig(0.0);
    demo::Timestamp stamp = make_stamp(20261208, 1030);
    stamp.prop_relative_ = false;
    stamp.prop_showTime_ = true;
    ui::Node root(900);
    stamp.build(root);
    stamp.attach_scheduler(rig.scheduler);
    stamp.mount(rig.services);
    check(rig.queue.size() == 0, "an absolute timestamp schedules no deadline");
    check_has(texts(root), "8 Dec 2026 10:30", "it still shows its date and time");
    stamp.unmount();
}

// The text on the page is the asked format; the full ISO value belongs to the hover card.
void test_timestamp_formats() {
    const auto shown = [](std::string_view format, bool show_time, int date) {
        Rig rig(0.0);
        demo::Timestamp stamp = make_stamp(date, 905);
        stamp.prop_relative_ = false;
        stamp.prop_format_ = format;
        stamp.prop_showTime_ = show_time;
        ui::Node root(900);
        stamp.build(root);
        stamp.attach_scheduler(rig.scheduler);
        stamp.mount(rig.services);
        const std::string text = texts(root);
        stamp.unmount();
        return text;
    };
    check(shown("date", false, 20261208) == "8 Dec 2026", "date format");
    check(shown("short", false, 20261208) == "8 Dec", "short format omits the year");
    check(shown("iso", false, 20261208) == "2026-12-08", "iso format");
    check(shown("iso", true, 20261208) == "2026-12-08 09:05", "showTime pads both fields");
    check(shown("date", true, 0) == "—", "no date shows the empty label only");
}

} // namespace

int main() {
    test_timer_ticks_pauses_and_resumes();
    test_static_timer_arms_nothing();
    test_timestamp_relative_time();
    test_timestamp_future_now_and_zone();
    test_absolute_timestamp_arms_nothing();
    test_timestamp_formats();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen clock tsx runtime tests passed\n";
    return 0;
}

// SPDX-License-Identifier: MIT

// Issue #290: DOM event to queued InputEvent to requested frame, through WebHost with fake page
// imports. The acceptance "a static page idles with zero frame callbacks" is counted here.

#include "tessera/testing/err_stream.hpp"
#include "web_host.hpp"

#include <limits>

namespace {

using namespace tessera;
using namespace tessera::hal::web;

int g_failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "web_host: " << message << "\n";
        ++g_failures;
    }
}

struct FakePage {
    int frame_requests = 0;
    int timer_requests = 0;
    double last_timer_seconds = -1.0;
    int frames_run = 0;
    bool keep_busy = false;
    double timer_wait = runtime::kNoDeadline;
};

WebHostCallbacks callbacks_for(FakePage& page) {
    WebHostCallbacks callbacks;
    callbacks.user = &page;
    callbacks.request_frame = [](void* user) { ++static_cast<FakePage*>(user)->frame_requests; };
    callbacks.wake_after = [](void* user, double seconds) {
        auto* page = static_cast<FakePage*>(user);
        ++page->timer_requests;
        page->last_timer_seconds = seconds;
    };
    return callbacks;
}

WebFrameResult run_frame(void* user, double /*now_seconds*/) {
    auto* page = static_cast<FakePage*>(user);
    ++page->frames_run;
    WebFrameResult result;
    result.tick.idle = !page->keep_busy;
    result.timer_wait_seconds = page->timer_wait;
    return result;
}

} // namespace

int main() {
    FakePage page;
    WebHost host(callbacks_for(page));
    host.set_frame_fn(&run_frame, &page);

    // A click is one down and one up; both queue, but only one frame is requested.
    DomPointerSample down;
    down.phase = DomPointerPhase::Down;
    down.type = DomPointerType::Mouse;
    down.button = 0;
    down.x = 4.0F;
    down.y = 5.0F;
    host.on_pointer(down);
    DomPointerSample up = down;
    up.phase = DomPointerPhase::Up;
    host.on_pointer(up);
    expect(page.frame_requests == 1, "two pointer events share one frame request");
    expect(host.input_queue().size() == 2, "both events are queued");
    ui::InputEvent event;
    expect(host.input_queue().pop(event) && event.type == ui::InputEventType::PointerDown &&
               event.x == 4.0F,
           "queue order and payload");

    host.on_frame_callback(16.0);
    expect(page.frames_run == 1, "the frame step ran");
    expect(page.frame_requests == 1 && page.timer_requests == 0,
           "settled: no further frame callback and no timer");

    // Idle for many page-lifetime events that carry no work: resize-less visibility no-ops.
    host.on_visibility(true);
    expect(page.frame_requests == 1, "redundant visibility change requests nothing");

    // Keyboard: Enter is a key only; a letter is a key plus text, still one request.
    host.on_frame_callback(32.0);
    DomKeySample enter;
    enter.key = "Enter";
    host.on_key(enter);
    expect(page.frame_requests == 2, "key input wakes the page");
    host.on_frame_callback(48.0);
    DomKeySample letter;
    letter.key = "x";
    const std::size_t before = host.input_queue().size();
    host.on_key(letter);
    expect(host.input_queue().size() == before + 2, "letter key + letter text queued");
    expect(page.frame_requests == 3, "key and text share one request");

    // A busy loop (animation) keeps asking; a pending timer parks with one timeout.
    page.keep_busy = true;
    host.on_frame_callback(64.0);
    expect(page.frame_requests == 4, "pending work requests the next frame");
    page.keep_busy = false;
    page.timer_wait = 0.25;
    host.on_frame_callback(80.0);
    expect(page.frame_requests == 4 && page.timer_requests == 1 && page.last_timer_seconds == 0.25,
           "a future timer arms one timeout and no frame");
    page.timer_wait = runtime::kNoDeadline;

    // Resize is reported once and wakes the page.
    host.on_wake();
    host.on_frame_callback(96.0);
    const int requests = page.frame_requests;
    host.on_resize({800.0F, 600.0F, 2.0F});
    expect(page.frame_requests == requests + 1, "resize wakes the page");
    expect(host.take_resize() && !host.take_resize(), "resize is consumed once");
    expect(host.metrics().width == 800.0F && host.metrics().device_pixel_ratio == 2.0F, "metrics");

    // Hidden: input still queues but requests nothing; showing repaints once.
    host.on_frame_callback(112.0);
    host.on_visibility(false);
    const int hidden_requests = page.frame_requests;
    host.on_pointer(down);
    expect(page.frame_requests == hidden_requests, "no request while hidden");
    host.on_visibility(true);
    expect(page.frame_requests == hidden_requests + 1, "showing the page requests one frame");

    // Issue #1499: a value the page could not have measured (NaN, an infinity, a coordinate no
    // canvas has) is not a sample and never reaches the queue or the frame scheduler.
    {
        WebHost guarded(callbacks_for(page));
        const std::size_t queued_before = guarded.input_queue().size();
        const int frames_before = page.frame_requests;
        const float nan = std::numeric_limits<float>::quiet_NaN();
        const float inf = std::numeric_limits<float>::infinity();
        DomPointerSample bad = down;
        bad.x = nan;
        guarded.on_pointer(bad);
        bad = down;
        bad.y = inf;
        guarded.on_pointer(bad);
        bad = down;
        bad.x = 1.0e30F;
        guarded.on_pointer(bad);
        bad = down;
        bad.pressure = nan;
        guarded.on_pointer(bad);
        bad = down;
        bad.timestamp_ms = nan;
        guarded.on_pointer(bad);
        DomWheelSample wheel;
        wheel.delta_y = nan;
        guarded.on_wheel(wheel);
        wheel = DomWheelSample{};
        wheel.x = inf;
        guarded.on_wheel(wheel);
        wheel = DomWheelSample{};
        wheel.delta_x = 1.0e30F;
        guarded.on_wheel(wheel);
        expect(guarded.input_queue().size() == queued_before,
               "an invalid pointer or wheel sample is dropped, not queued");
        expect(page.frame_requests == frames_before, "a dropped sample does not request a frame");

        // Finite, in-range values are still input.
        guarded.on_pointer(down);
        wheel = DomWheelSample{};
        wheel.delta_y = 100.0F;
        guarded.on_wheel(wheel);
        expect(guarded.input_queue().size() == queued_before + 2, "a valid sample still queues");
    }
    {
        // A resize outside what `AppHost::resize` accepts (1..65535, a scale of at most 8) is
        // dropped: forwarding it would make the host throw at its own boundary.
        WebHost guarded(callbacks_for(page));
        guarded.on_resize({800.0F, 600.0F, 2.0F});
        expect(guarded.take_resize(), "a valid resize is accepted");
        const WebSurfaceMetrics kept = guarded.metrics();
        guarded.on_resize({std::numeric_limits<float>::quiet_NaN(), 600.0F, 2.0F});
        guarded.on_resize({800.0F, std::numeric_limits<float>::infinity(), 2.0F});
        guarded.on_resize({0.0F, 600.0F, 2.0F});
        guarded.on_resize({-1.0F, 600.0F, 2.0F});
        guarded.on_resize({70000.0F, 600.0F, 2.0F});
        guarded.on_resize({800.0F, 600.0F, 0.0F});
        guarded.on_resize({800.0F, 600.0F, std::numeric_limits<float>::quiet_NaN()});
        guarded.on_resize({800.0F, 600.0F, 9.0F});
        expect(!guarded.take_resize(), "an invalid resize is not reported as a size change");
        expect(guarded.metrics().width == kept.width && guarded.metrics().height == kept.height &&
                   guarded.metrics().device_pixel_ratio == kept.device_pixel_ratio,
               "an invalid resize leaves the last valid metrics in place");
    }

    // Overflow is counted, never silent.
    WebHost small(callbacks_for(page), 2);
    for (int i = 0; i < 10; ++i) {
        small.on_pointer(down);
    }
    expect(small.dropped_events() > 0, "overflow is counted");

    WebHost claims(callbacks_for(page));
    // The app's accelerator table decides which chords the page keeps from the browser.
    struct Claim {
        int asked = 0;
    } claim;
    claims.set_key_claim(
        [](void* user, const ui::InputEvent& event) {
            ++static_cast<Claim*>(user)->asked;
            return event.key == static_cast<ui::KeyCode>('S') &&
                   (event.modifiers & ui::Modifier::Control) == ui::Modifier::Control;
        },
        &claim);
    DomKeySample save;
    save.key = "s";
    save.modifiers = kModControl;
    expect(claims.on_key(save), "a chord the app registered is claimed");
    save.key = "x";
    expect(!claims.on_key(save), "another chord is not claimed");
    save.down = false;
    save.key = "s";
    expect(!claims.on_key(save) && claim.asked == 2, "a key-up is never claimed or asked about");
    claims.set_key_claim(nullptr, nullptr);
    save.down = true;
    expect(!claims.on_key(save), "with no claim function nothing is claimed");

    return g_failures == 0 ? 0 : 1;
}

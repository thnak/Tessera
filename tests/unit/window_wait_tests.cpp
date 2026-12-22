// SPDX-License-Identifier: MIT

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "tessera/hal/platform.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/hal/window.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>
#include <windows.h>

namespace {

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "window_wait: " << message << "\n";
    }
    return condition;
}

HWND find_window(std::string_view title) {
    return FindWindowA(nullptr, std::string(title).c_str());
}

bool contains_close(const std::array<tessera::hal::WindowEvent, 16>& events, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        if (events[i].type == tessera::hal::WindowEventType::Close) {
            return true;
        }
    }
    return false;
}

std::thread post_close_soon(HWND window) {
    return std::thread([window]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        (void)PostMessageW(window, WM_CLOSE, 0, 0);
    });
}

} // namespace

int main() {
    using tessera::hal::Platform;
    using tessera::hal::PlatformDesc;
    using tessera::hal::WindowEvent;

    const std::string suffix = std::to_string(GetCurrentProcessId());
    tessera::hal::PlatformDesc platform_desc;
    auto platform = tessera::hal::create_platform(platform_desc);
    if (!expect(platform != nullptr && platform->supports_infinite_wait(),
                "create_platform returns an unbounded Win32 platform")) {
        return 1;
    }
    tessera::hal::WindowDesc desc;
    desc.width = 320;
    desc.height = 200;
    desc.visible = false;

    // 1. An idle window times out instead of spinning.
    desc.title = "Tessera wait timeout " + suffix;
    auto window = platform->create_window(desc);
    if (!expect(window != nullptr, "create_window returns a window")) {
        return 1;
    }
    const HWND hwnd = find_window(desc.title);
    if (!expect(hwnd != nullptr, "native window exists")) {
        return 2;
    }

    double start = tessera::hal::steady_now_seconds();
    (void)platform->pump(0.03);
    double elapsed = tessera::hal::steady_now_seconds() - start;
    std::array<WindowEvent, 16> events{};
    if (!expect(window->poll_events(events) == 0, "idle wait reports no event") ||
        !expect(elapsed >= 0.02, "idle wait blocks for the timeout") ||
        !expect(elapsed < 2.0, "idle wait is bounded")) {
        return 3;
    }

    // 2. A deadline in the past returns immediately without waiting.
    start = tessera::hal::steady_now_seconds();
    (void)platform->pump(0.0);
    elapsed = tessera::hal::steady_now_seconds() - start;
    if (!expect(window->poll_events(events) == 0, "past deadline returns no event") ||
        !expect(elapsed < 0.5, "past deadline returns immediately")) {
        return 4;
    }

    // 2b. A frame-sized wait must land near its deadline rather than overshooting it.
    constexpr double kFrameWait = 1.0 / 60.0;
    constexpr int kFrameWaitSamples = 15;
    std::array<double, kFrameWaitSamples> frame_waits{};
    for (double& sample : frame_waits) {
        start = tessera::hal::steady_now_seconds();
        (void)platform->pump(kFrameWait);
        sample = tessera::hal::steady_now_seconds() - start;
        (void)window->poll_events(events);
    }
    std::sort(frame_waits.begin(), frame_waits.end());
    const double fastest_wait = frame_waits.front();
    if (!expect(fastest_wait >= kFrameWait * 0.9, "frame-sized wait does not return early") ||
        !expect(fastest_wait < 0.040, "frame-sized wait lands near its deadline")) {
        std::cerr << "window_wait: fastest frame-sized wait " << fastest_wait * 1000.0
                  << " ms, median " << frame_waits[kFrameWaitSamples / 2] * 1000.0 << " ms, worst "
                  << frame_waits.back() * 1000.0 << " ms\n";
        return 12;
    }

    // 3. A posted WM_CLOSE wakes a blocked wait and is delivered as a normalized Close event.
    std::thread poster = post_close_soon(hwnd);
    start = tessera::hal::steady_now_seconds();
    (void)platform->pump(2.0);
    elapsed = tessera::hal::steady_now_seconds() - start;
    poster.join();
    if (!expect(elapsed < 2.0, "posted WM_CLOSE wakes the wait quickly")) {
        return 5;
    }

    std::size_t count = window->poll_events(events);
    if (!expect(contains_close(events, count), "poll_events yields Close after the wake")) {
        return 6;
    }
    // The delivered Close is no longer "pending", so a zero-timeout wait reports no event.
    (void)platform->pump(-1.0);
    if (!expect(window->poll_events(events) == 0, "delivered Close is not pending again")) {
        return 7;
    }
    window.reset();

    // 4. A close wakes the platform before a future deadline.
    desc.title = "Tessera wait deadline " + suffix;
    auto deadline_window = platform->create_window(desc);
    if (!expect(deadline_window != nullptr, "create_window returns a second window")) {
        return 8;
    }
    const HWND deadline_hwnd = find_window(desc.title);
    if (!expect(deadline_hwnd != nullptr, "second native window exists")) {
        return 9;
    }

    std::thread deadline_poster = post_close_soon(deadline_hwnd);
    start = tessera::hal::steady_now_seconds();
    (void)platform->pump(2.0);
    elapsed = tessera::hal::steady_now_seconds() - start;
    deadline_poster.join();
    count = deadline_window->poll_events(events);
    if (!expect(contains_close(events, count), "second window yields Close") ||
        !expect(elapsed < 2.0, "future deadline close wake is quick")) {
        return 10;
    }
    deadline_window.reset();

    // 6. The completion wake (issue #842). The platform's wake ends an idle park in milliseconds.
    desc.title = "Tessera wait wake " + suffix;
    auto wake_window = platform->create_window(desc);
    if (!expect(wake_window != nullptr, "the wake window exists")) {
        return 12;
    }
    start = tessera::hal::steady_now_seconds();
    (void)platform->pump(0.05);
    elapsed = tessera::hal::steady_now_seconds() - start;
    if (!expect(wake_window->poll_events(events) == 0 && elapsed >= 0.03,
                "an idle wake does not end a wait by itself")) {
        return 13;
    }
    std::thread waker([&platform]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        platform->wake();
        platform->wake();
        platform->wake();
    });
    start = tessera::hal::steady_now_seconds();
    (void)platform->pump(5.0);
    elapsed = tessera::hal::steady_now_seconds() - start;
    waker.join();
    // Consume any of the burst that landed after the park's drain, so the check below is about
    // wakes not being sticky rather than the scheduler interleaving the waker thread.
    (void)platform->pump(0.0);
    if (!expect(elapsed >= 0.03, "a worker wake ends the park early") ||
        !expect(elapsed < 1.0, "the wake lands long before the 5 s timeout")) {
        return 14;
    }
    // A stray window message can end any one park early; a sticky wake would end all of them.
    bool blocked = false;
    for (int attempt = 0; attempt < 5 && !blocked; ++attempt) {
        start = tessera::hal::steady_now_seconds();
        (void)platform->pump(0.05);
        blocked = tessera::hal::steady_now_seconds() - start >= 0.03;
    }
    if (!expect(blocked,
                "a consumed burst of wakes leaves nothing pending: the next park blocks")) {
        return 15;
    }
    constexpr int kTrials = 20;
    std::array<double, kTrials> latency{};
    for (int trial = 0; trial < kTrials; ++trial) {
        std::atomic<double> woke_at{-1.0};
        std::thread trial_waker([&]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            woke_at = tessera::hal::steady_now_seconds();
            platform->wake();
            platform->wake();
            platform->wake();
        });
        start = tessera::hal::steady_now_seconds();
        // A desktop delivers messages of its own, which end a park too: park again until the
        // waker has run. A wake that is lost still shows, as the 5 s timeout.
        double returned_at = 0.0;
        do {
            (void)platform->pump(5.0);
            returned_at = tessera::hal::steady_now_seconds();
        } while (woke_at.load() < 0.0 && returned_at - start < 1.0);
        trial_waker.join();
        if (!expect(returned_at >= woke_at && returned_at - start < 1.0,
                    "a worker wake ends the park in every trial")) {
            return 16;
        }
        latency[static_cast<std::size_t>(trial)] = returned_at - woke_at;
        (void)platform->pump(0.0);
    }
    std::sort(latency.begin(), latency.end());
    std::cout << "window_wait: wake-to-return latency median " << latency[kTrials / 2] * 1000.0
              << " ms, max " << latency.back() * 1000.0 << " ms over " << kTrials << " trials\n";
    if (!expect(latency.back() < 0.1, "every wake lands within 100 ms")) {
        return 17;
    }
    wake_window.reset();

    std::cout << "window_wait: ok\n";
    return 0;
}
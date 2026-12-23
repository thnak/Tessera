// SPDX-License-Identifier: MIT
//
// game_loop: the fixed-step external-loop sample for issue #1852. Tessera does not own this loop;
// the app does. Each iteration the app waits on the handles Tessera exposes (the platform wake and,
// on X11/Wayland, the display input fd), services its own simulation on a fixed timestep, and asks
// the host for one bounded iteration with `run_once(0)`. A settled scene presents nothing, so an
// idle frame costs no GPU work.
//
// Modes:
//   game_loop                       visible fixed-step window (60 Hz simulation, render on damage)
//   game_loop --hidden --frames 5   CI smoke: hidden window, five presented frames
//   game_loop --smoke               deterministic headless check: a settled loop presents nothing,
//                                   and one simulated step reaches the scene (skips with no GPU)

#include "scene.hpp"
#include "tessera/app/lifecycle_sink.hpp"
#include "tessera/app/window.hpp"
#include "tessera/hal/platform.hpp"
#include "tessera/hal/window.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string_view>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <poll.h>
#endif

#ifndef TESSERA_SAMPLE_FONT
#define TESSERA_SAMPLE_FONT "tests/fixtures/fonts/NotoSans-Regular.ttf"
#endif

namespace {

namespace app = tessera::app;
namespace hal = tessera::hal;
namespace ui = tessera::ui;

constexpr double kFixedStep = 1.0 / 60.0;
constexpr int kPresentAttempts = 400;

struct Args {
    bool smoke = false;
    bool hidden = false;
    int frames = 0;
};

double now_seconds() {
    using Clock = std::chrono::steady_clock;
    return std::chrono::duration<double>(Clock::now().time_since_epoch()).count();
}

int wait_milliseconds(double seconds) {
    if (!(seconds > 0.0)) {
        return 0;
    }
    const double milliseconds = std::ceil(seconds * 1000.0);
    return milliseconds >= 2147483647.0 ? 2147483647 : static_cast<int>(milliseconds);
}

// The app's own wait, not Tessera's: block until the platform wake fires, input is queued (the
// X11/Wayland input fd), or the next fixed-step deadline expires. It never runs Tessera code;
// `run_once` drains whatever became ready. Polling the fds never consumes OS data.
void wait_for_events(app::WindowHost& host, double seconds) {
    const hal::WakeHandle wake = host.wake_handle();
    const hal::Platform* platform = host.platform();
    const hal::WakeHandle input =
        platform != nullptr ? platform->input_wake_handle() : hal::WakeHandle{};
    const int milliseconds = wait_milliseconds(seconds);
#if defined(_WIN32)
    // Win32 has no input fd: the host's message pump dispatches into Tessera's window procedures,
    // and the wake is an OS event the same wait joins.
    MSG message;
    while (::PeekMessageW(&message, nullptr, 0U, 0U, PM_REMOVE) != 0) {
        ::TranslateMessage(&message);
        ::DispatchMessageW(&message);
    }
    HANDLE wake_event = static_cast<HANDLE>(wake.os_event);
    if (wake_event != nullptr) {
        (void)::MsgWaitForMultipleObjectsEx(1U, &wake_event, static_cast<DWORD>(milliseconds),
                                            QS_ALLINPUT, 0U);
    } else if (milliseconds > 0) {
        ::Sleep(static_cast<DWORD>(milliseconds));
    }
#else
    std::array<pollfd, 2> descriptors{};
    nfds_t count = 0;
    if (wake.fd >= 0) {
        descriptors[count++] = pollfd{wake.fd, POLLIN, 0};
    }
    if (input.fd >= 0 && input.fd != wake.fd) {
        descriptors[count++] = pollfd{input.fd, POLLIN, 0};
    }
    (void)::poll(descriptors.data(), count, milliseconds);
#endif
}

class CloseSink final : public app::LifecycleSink {
public:
    explicit CloseSink(bool& running)
        : running_(running) {}
    void on_window_lifecycle(const hal::WindowEvent& event) override {
        if (event.type == hal::WindowEventType::Close) {
            running_ = false;
        }
    }

private:
    bool& running_;
};

struct Session {
    explicit Session(const Args& args) {
        game_loop::build(root, state);
        app::WindowOptions options;
        options.title = "Tessera fixed-step host loop";
        options.width = game_loop::kWidth;
        options.height = game_loop::kHeight;
        options.visible = !(args.hidden || args.smoke);
        options.font_path = TESSERA_SAMPLE_FONT;
        options.blocking_font_load = args.smoke; // the headless check pumps for its first frame
        host = std::make_unique<app::WindowHost>(root, game_loop::stylesheet(), options);
        if (host->available()) {
            host->set_lifecycle_sink(&close);
        }
    }

    [[nodiscard]] bool available() const {
        return host != nullptr && host->available();
    }

    // `root`, `state` and `running` are declared before the host so the host (which borrows the
    // root and the sink) is destroyed first.
    ui::Node root{1};
    game_loop::State state;
    bool running = true;
    CloseSink close{running};
    std::unique_ptr<app::WindowHost> host;
};

bool pump_until_presented(app::WindowHost& host) {
    for (int attempt = 0; attempt < kPresentAttempts; ++attempt) {
        if (host.pump()) {
            return true;
        }
    }
    return false;
}

int run_smoke(const Args& args) {
    Session session(args);
    if (!session.available()) {
        std::cout << "game_loop: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    app::WindowHost& host = *session.host;
    if (!pump_until_presented(host)) {
        std::cout << "game_loop: skipped (no frame was presented)\n";
        return 0;
    }

    // Idle: the app services its own work but writes no scene state, so the settled host must
    // present nothing. This is the issue's zero-presents clause for an external loop.
    const auto presented = host.stats().presented;
    for (int iteration = 0; iteration < 32; ++iteration) {
        (void)host.pump();
    }
    if (host.stats().presented != presented) {
        std::cerr << "game_loop: a settled external loop presented a frame\n";
        return 1;
    }
    if (host.next_wait_seconds() < 0.0) {
        std::cerr << "game_loop: a settled host reported a negative wait\n";
        return 1;
    }

    // One fixed simulation step must dirty the scene, reach layout, present, and move the box.
    if (session.state.box == nullptr) {
        std::cerr << "game_loop: the scene has no box node\n";
        return 1;
    }
    const float before = session.state.box->bounds().x;
    game_loop::simulate(session.state, 0.05F);
    if (!pump_until_presented(host)) {
        std::cerr << "game_loop: a simulated step presented no frame\n";
        return 1;
    }
    const float after = session.state.box->bounds().x;
    if (!(std::abs(after - before) > 1.0F)) {
        std::cerr << "game_loop: the simulated position did not reach the scene\n";
        return 1;
    }
    std::cout << "game_loop: smoke ok (idle presents 0, box x " << before << " -> " << after
              << ")\n";
    return 0;
}

int run_windowed(const Args& args) {
    Session session(args);
    if (!session.available()) {
        std::cout << "game_loop: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    app::WindowHost& host = *session.host;
    double previous = now_seconds();
    double accumulator = 0.0;
    std::uint64_t steps = 0;
    const auto frame_limit = args.frames > 0 ? static_cast<std::uint64_t>(args.frames) : 0U;
    while (session.running && (frame_limit == 0 || host.stats().presented < frame_limit)) {
        // Wake at input, a platform wake, or the next fixed-step deadline, whichever is first.
        double wait = host.next_wait_seconds();
        const double until_step = kFixedStep - accumulator;
        if (!(wait <= until_step)) { // infinity (settled) and anything later yield to the step
            wait = until_step;
        }
        wait_for_events(host, wait > 0.0 ? wait : 0.0);

        const double at = now_seconds();
        double elapsed = at - previous;
        previous = at;
        // A stalled loop (debugger, a sleep) must not simulate a burst of catch-up steps.
        if (elapsed > 0.25) {
            elapsed = 0.25;
        }
        accumulator += elapsed;
        while (accumulator >= kFixedStep) {
            game_loop::simulate(session.state, static_cast<float>(kFixedStep));
            accumulator -= kFixedStep;
            ++steps;
        }
        // The one host iteration: input, timers, style/layout/paint, at most one present. Because
        // the simulation dirties the scene each step, this presents at the simulation rate.
        (void)host.run_once(0.0);
    }
    const auto& stats = host.stats();
    std::cout << "game_loop: frames=" << stats.frames << " presented=" << stats.presented
              << " steps=" << steps << "\n";
    return 0;
}

Args parse_args(int argc, char** argv) {
    Args args;
    for (int index = 1; index < argc; ++index) {
        const std::string_view arg = argv[index];
        if (arg == "--smoke") {
            args.smoke = true;
        } else if (arg == "--hidden") {
            args.hidden = true;
        } else if (arg == "--frames" && index + 1 < argc) {
            args.frames = std::atoi(argv[++index]);
        } else if (arg == "--help" || arg == "-h") {
            std::cout << "usage: game_loop [--smoke] [--hidden] [--frames N]\n";
            std::exit(0);
        } else {
            std::cerr << "game_loop: unknown argument " << arg << "\n";
            std::exit(2);
        }
    }
    return args;
}

} // namespace

int main(int argc, char** argv) {
    const Args args = parse_args(argc, argv);
    return args.smoke ? run_smoke(args) : run_windowed(args);
}

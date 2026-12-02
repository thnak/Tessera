// SPDX-License-Identifier: MIT

#include "bench.hpp"

#include "tessera/ui/input.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <ctime>
#include <functional>
#include <iostream>
#include <vector>

namespace guibench {
namespace {

// CPU time of the calling thread in ms (the wall clock elsewhere): the UI thread's own work,
// without the software rasterizer's worker threads that a GPU-less machine adds to a frame.
double thread_cpu_ms() {
#if defined(__linux__)
    timespec ts{};
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) == 0) {
        return static_cast<double>(ts.tv_sec) * 1000.0 + static_cast<double>(ts.tv_nsec) / 1.0e6;
    }
#endif
    return std::chrono::duration<double, std::milli>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

} // namespace

void run_bench(tessera::app::WindowHost& host, DashboardService& service, int count,
               const std::string& only) {
    using Clock = std::chrono::steady_clock;
    struct Scenario {
        const char* name;
        std::function<void(int)> act;
    };
    const auto wheel = [&](float y, float dy) {
        tessera::ui::InputEvent e;
        e.type = tessera::ui::InputEventType::Wheel;
        e.x = 700.0F;
        e.y = y;
        e.dy = dy;
        e.pointer_id = 1;
        e.pointer_kind = tessera::ui::PointerKind::Mouse;
        e.is_primary = true;
        host.post_input(e);
    };
    const auto move = [&](float x, float y) {
        tessera::ui::InputEvent e;
        e.type = tessera::ui::InputEventType::PointerMove;
        e.x = x;
        e.y = y;
        e.pointer_id = 1;
        e.pointer_kind = tessera::ui::PointerKind::Mouse;
        e.is_primary = true;
        host.post_input(e);
    };
    const std::array<Scenario, 11> scenarios{{
        {"idle", [](int) {}},
        {"menu", [&](int) { service.toggle_menu(); }},
        {"compare", [&](int) { service.toggle_compare(); }},
        {"filter", [&](int) { service.toggle_status(0); }},
        {"sort", [&](int) { service.sort_amount(); }},
        {"search", [&](int i) { service.search((i & 1) != 0 ? "" : "zzzz"); }},
        {"segment", [&](int i) { service.set_segment(i % 3); }},
        {"page-messages", [&](int i) { service.select_nav((i & 1) != 0 ? 0 : 6); }},
        {"live-tick",
         [&](int) {
             if (!service.live()) {
                 service.toggle_live();
             }
             service.tick();
         }},
        {"hover", [&](int i) { move(600.0F, 620.0F + 52.0F * static_cast<float>(i % 8)); }},
        {"scroll", [&](int i) { wheel(500.0F, (i & 1) != 0 ? -120.0F : 120.0F); }},
    }};
    (void)host.run(3);
    for (const Scenario& scenario : scenarios) {
        if (!only.empty() && only != scenario.name) {
            continue;
        }
        std::vector<double> ms;
        std::vector<double> cpu;
        for (int i = 0; i <= count; ++i) {
            const auto begin = Clock::now();
            const double cpu_begin = thread_cpu_ms();
            scenario.act(i);
            for (int guard = 0; guard < 8; ++guard) {
                if (host.run(1).presented > 0) {
                    break;
                }
            }
            if (i > 0) {
                cpu.push_back(thread_cpu_ms() - cpu_begin);
                ms.push_back(
                    std::chrono::duration<double, std::milli>(Clock::now() - begin).count());
            }
            (void)host.run(2); // settle so the next input starts from rest
            if (i == 0) {
                // A profiler attaches here, after the warm-up iteration, and detaches at bench-end.
                std::cout << "bench-begin " << scenario.name << " iterations=" << count
                          << std::endl;
            }
        }
        std::cout << "bench-end " << scenario.name << std::endl;
        std::sort(ms.begin(), ms.end());
        std::sort(cpu.begin(), cpu.end());
        std::cout << "bench " << scenario.name << " rows=" << service.rows()
                  << " median_ms=" << ms[ms.size() / 2] << " min_ms=" << ms.front()
                  << " main_cpu_median_ms=" << cpu[cpu.size() / 2] << "\n";
    }
}

} // namespace guibench

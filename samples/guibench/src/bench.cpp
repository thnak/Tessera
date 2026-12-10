// SPDX-License-Identifier: MIT

#include "bench.hpp"

#include "tessera/runtime/heap_trim.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/layout/yoga_counters.hpp"
#include "tessera/ui/perf_counters.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#if defined(__linux__)
#include <unistd.h>
#endif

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

// Resident set in KiB (Linux statm), 0 elsewhere: the per-element memory slope of ADR-087.
std::size_t resident_kib() {
#if defined(__linux__)
    if (std::FILE* statm = std::fopen("/proc/self/statm", "r")) {
        unsigned long size = 0;
        unsigned long resident = 0;
        const int read = std::fscanf(statm, "%lu %lu", &size, &resident);
        std::fclose(statm);
        if (read == 2) {
            return static_cast<std::size_t>(resident) *
                   static_cast<std::size_t>(sysconf(_SC_PAGESIZE)) / 1024;
        }
    }
#endif
    return 0;
}

// The high-water mark of the resident set in KiB (Linux VmHWM): the first layout's peak, which the
// resident set at rest no longer shows once rows are parked.
std::size_t peak_resident_kib() {
#if defined(__linux__)
    if (std::FILE* status = std::fopen("/proc/self/status", "r")) {
        char line[256];
        std::size_t kib = 0;
        while (std::fgets(line, sizeof(line), status) != nullptr) {
            if (std::sscanf(line, "VmHWM: %zu kB", &kib) == 1) {
                break;
            }
        }
        std::fclose(status);
        return kib;
    }
#endif
    return 0;
}

// Nodes the passes visit: the scene less what a parked node hides.
std::size_t count_live_nodes(const tessera::ui::Node& node) {
    std::size_t total = 1;
    for (const auto& child : node.live_children()) {
        total += count_live_nodes(*child);
    }
    return total;
}

std::size_t count_nodes(const tessera::ui::Node& node) {
    std::size_t total = 1;
    for (const auto& child : node.children()) {
        total += count_nodes(*child);
    }
    return total;
}

// Nodes per element kind, and how many sit under a subtree the page keeps in the tree but hides by
// class (the menu, the spinner, the search placeholder): the reference's element count has neither
// the hidden nodes nor ours, so the gap to its numbers is read off this line.
void count_kinds(const tessera::ui::Node& node, bool hidden,
                 std::map<std::string, std::size_t>& kinds, std::size_t& hidden_nodes) {
    const std::string_view classes = node.class_name();
    const bool here = hidden || classes.find("hidden") != std::string_view::npos ||
                      classes.find("menu-shut") != std::string_view::npos;
    ++kinds[std::string(node.element_kind().name())];
    if (here) {
        ++hidden_nodes;
    }
    for (const auto& child : node.children()) {
        count_kinds(*child, here, kinds, hidden_nodes);
    }
}

} // namespace

void run_bench(tessera::app::WindowHost& host, tessera::ui::Node& root, DashboardService& service,
               int count, const std::string& only) {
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
    std::vector<tessera::ui::Node*> inserted;
    const auto struct3 = [&](int) {
        tessera::ui::Node& parent = *root.children().front();
        if (inserted.empty()) {
            for (std::uint64_t i = 0; i < 3; ++i) {
                tessera::ui::Node& added =
                    parent.add_child(std::make_unique<tessera::ui::Node>(9000000 + i));
                added.set_element_kind("View");
                inserted.push_back(&added);
            }
        } else {
            for (tessera::ui::Node* added : inserted) {
                (void)parent.remove_child(*added);
            }
            inserted.clear();
        }
    };
    const std::array<Scenario, 12> scenarios{{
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
        {"struct3", struct3},
    }};
    (void)host.run(3);
    {
        // The realized node count and the resident set at rest: their ratio is the per-element
        // memory cost, and the slope across --rows values is what windowing has to bend.
        const std::size_t nodes = count_nodes(root);
        const std::size_t kib = resident_kib();
        // The live heap, which unlike the resident set does not hide in the allocator's free
        // memory.
        const auto heap = tessera::runtime::heap_sample();
        const auto arena = tessera::ui::layout::yoga_arena_stats();
        std::cout << "bench-memory rows=" << service.rows() << " nodes=" << nodes
                  << " resident_mib=" << static_cast<double>(kib) / 1024.0 << " heap_in_use_mib="
                  << (heap ? static_cast<double>(heap->in_use) / (1024.0 * 1024.0) : 0.0)
                  << " bytes_per_node=" << (nodes > 0 ? kib * 1024 / nodes : 0)
                  << " yoga_live=" << arena.live_nodes << " yoga_chunks=" << arena.chunks
                  << " yoga_huge=" << arena.huge_chunks << " live_nodes=" << count_live_nodes(root)
                  << " yoga_peak=" << arena.peak_live_nodes
                  << " rss_peak_mib=" << static_cast<double>(peak_resident_kib()) / 1024.0
                  << std::endl;
#if defined(__linux__)
        // tools/bench/linux_heap: with the profiler preloaded, GUIBENCH_SNAPSHOT=1 writes the live
        // blocks here, at rest, so the per-owner ledger matches this line
        // (docs/design/node-footprint.md).
        if (std::getenv("GUIBENCH_SNAPSHOT") != nullptr) {
            std::raise(SIGUSR1);
        }
#endif
    }
    {
        std::map<std::string, std::size_t> kinds;
        std::size_t hidden_nodes = 0;
        count_kinds(root, false, kinds, hidden_nodes);
        std::cout << "bench-kinds rows=" << service.rows() << " hidden=" << hidden_nodes;
        for (const auto& [name, total] : kinds) {
            std::cout << " " << name << "=" << total;
        }
        std::cout << std::endl;
    }
    for (const Scenario& scenario : scenarios) {
        if (!only.empty() && only != scenario.name) {
            continue;
        }
        std::vector<double> ms;
        std::vector<double> cpu;
        std::vector<double> settled_cpu; // the same iteration including the settle frames
        // The action alone (the app's own service work, e.g. guibench's O(N) publish_orders) and
        // the rest of the iteration (the engine: update, style, layout, paint): the 3,000 vs 30,000
        // comparison is about the engine, so the two are reported apart.
        std::vector<double> act_cpu;
        std::vector<double> engine_cpu;
        tessera::ui::perf::CounterSnapshot counters_before{};
        // The Yoga cache hit/miss counters of the bench-counters line (off elsewhere).
        tessera::ui::layout::enable_yoga_event_counters();
        double first_ms = 0.0; // the warm-up iteration: the first time a page is shown
        for (int i = 0; i <= count; ++i) {
            const auto begin = Clock::now();
            const double cpu_begin = thread_cpu_ms();
            scenario.act(i);
            const double act_end = thread_cpu_ms();
            for (int guard = 0; guard < 8; ++guard) {
                if (host.run(1).presented > 0) {
                    break;
                }
            }
            if (i > 0) {
                cpu.push_back(thread_cpu_ms() - cpu_begin);
                act_cpu.push_back(act_end - cpu_begin);
                engine_cpu.push_back(thread_cpu_ms() - act_end);
                ms.push_back(
                    std::chrono::duration<double, std::milli>(Clock::now() - begin).count());
            }
            if (i == 0) {
                first_ms = std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
            }
            (void)host.run(2); // settle so the next input starts from rest
            if (i > 0) {
                settled_cpu.push_back(thread_cpu_ms() - cpu_begin);
            }
            if (i == 0) {
                // A profiler attaches here, after the warm-up iteration, and detaches at bench-end.
                counters_before = tessera::ui::perf::snapshot();
                std::cout << "bench-begin " << scenario.name << " iterations=" << count
                          << std::endl;
            }
        }
        std::cout << "bench-end " << scenario.name << std::endl;
        // Whole-tree work per iteration (perf_counters.hpp): what a change costs in nodes visited,
        // which a timing on a noisy box cannot say.
        {
            const auto moved =
                tessera::ui::perf::delta(counters_before, tessera::ui::perf::snapshot());
            std::cout << "bench-counters " << scenario.name << " iterations=" << count;
            for (std::size_t c = 0; c < tessera::ui::perf::kCounterCount; ++c) {
                std::cout << ' ' << tessera::ui::perf::kCounterNames[c] << '='
                          << static_cast<double>(moved[c]) / static_cast<double>(count);
            }
            std::cout << "\n";
            // Totals since start: a windowing fallback is decided once, so it is not in the delta.
            const auto totals = tessera::ui::perf::snapshot();
            std::cout << "bench-window " << scenario.name;
            for (const auto c : {tessera::ui::perf::Counter::WindowFallbackNotColumn,
                                 tessera::ui::perf::Counter::WindowFallbackNoScroller,
                                 tessera::ui::perf::Counter::WindowFallbackSmall,
                                 tessera::ui::perf::Counter::WindowFallbackNoViewport}) {
                std::cout << ' ' << tessera::ui::perf::kCounterNames[static_cast<std::size_t>(c)]
                          << '=' << totals[static_cast<std::size_t>(c)];
            }
            std::cout << "\n";
            // The memory the scenario left behind: the layout tree's arena after parked rows were
            // compacted, and the resident set and heap next to the at-rest line above.
            const auto arena_after = tessera::ui::layout::yoga_arena_stats();
            const auto heap_after = tessera::runtime::heap_sample();
            std::cout << "bench-arena " << scenario.name << " yoga_live=" << arena_after.live_nodes
                      << " yoga_chunks=" << arena_after.chunks
                      << " yoga_huge=" << arena_after.huge_chunks
                      << " resident_mib=" << static_cast<double>(resident_kib()) / 1024.0
                      << " heap_in_use_mib="
                      << (heap_after ? static_cast<double>(heap_after->in_use) / (1024.0 * 1024.0)
                                     : 0.0)
                      << std::endl;
        }
        std::sort(ms.begin(), ms.end());
        std::sort(cpu.begin(), cpu.end());
        std::sort(settled_cpu.begin(), settled_cpu.end());
        std::sort(act_cpu.begin(), act_cpu.end());
        std::sort(engine_cpu.begin(), engine_cpu.end());
        std::cout << "bench " << scenario.name << " rows=" << service.rows()
                  << " first_ms=" << first_ms << " median_ms=" << ms[ms.size() / 2]
                  << " min_ms=" << ms.front() << " main_cpu_median_ms=" << cpu[cpu.size() / 2]
                  << " act_cpu_median_ms=" << act_cpu[act_cpu.size() / 2]
                  << " engine_cpu_median_ms=" << engine_cpu[engine_cpu.size() / 2]
                  << " settled_cpu_median_ms=" << settled_cpu[settled_cpu.size() / 2] << "\n";
    }
}

} // namespace guibench

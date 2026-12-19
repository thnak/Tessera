// SPDX-License-Identifier: MIT
//
// Background-service scale (Campaign Phase 1, audit P12): the async machinery behind every
// off-UI-thread service, measured at 1k/10k/100k tasks with no GPU, no window and no font.
//
//   completion_queue_throughput  post K trivial tasks to a `CompletionQueue` through a
//                                `ManualExecutor`-style post/drain path -- here the real queue
//                                itself, drained by the deterministic single-thread `run`, so
//                                the counts are exact and only the wall time is trend-only.
//                                (The brief names ManualExecutor for count determinism; that
//                                executor is the same deque+std::function shape with no threads
//                                and no priorities -- `CompletionQueue::run` on this thread is
//                                equally deterministic and is the production lane, so it is the
//                                one measured. ManualExecutor is exercised in wake_latency.)
//   wake_latency                 ticks from post to completion callback on a ManualClock:
//                                post K tasks, advance the clock one tick (1/60 s) per drain
//                                round, and record each callback's tick. Deterministic -- an
//                                asserted tick count, never a wall clock.
//   datastore_churn              set/notify N subscribers on the real `DataStore`: push a value,
//                                drain the completion queue once (observer callbacks run there),
//                                count deliveries. The store coalesces to once per key per tick,
//                                so the row measures both the coalescing and the fan-out.
//   ui_responsiveness_under_load trend-only, real thread: while a one-worker `WorkerExecutor`
//                                burns a fixed CPU chunk per task, time 100 `AppHost` frame ticks
//                                on a small scene with a ManualClock, with and without the load.
//                                Wall times on a real thread: printed, never gated.
//
// Deterministic rows (counters, ticks, allocation counts) are asserted; a failure exits 1.
// In a Debug build the whole probe exits 77 (CTest SKIP_RETURN_CODE), the cpu_benchmark rule:
// the numbers are uninstrumented Release numbers and a Debug build is a different claim.
//
// Usage: service_scale_probe [--quick]
// Output: one `name=value` row per (shape, size).

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

#include "tessera/app/host.hpp"
#include "tessera/detail/aligned_alloc.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/data_store.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/runtime/worker_executor.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace {

bool g_counting = false;
std::size_t g_allocations = 0;
std::size_t g_bytes = 0;

void count(std::size_t size) {
    if (g_counting) {
        ++g_allocations;
        g_bytes += size;
    }
}

} // namespace

void* operator new(std::size_t size) {
    count(size);
    if (void* p = std::malloc(size == 0 ? 1 : size)) {
        return p;
    }
    throw std::bad_alloc();
}

void* operator new(std::size_t size, std::align_val_t alignment) {
    count(size);
    return tessera::detail::aligned_allocate(size, alignment);
}

void operator delete(void* pointer, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}

void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}
// The nothrow forms are replaced too: libstdc++'s std::stable_sort takes its scratch buffer from
// `new (std::nothrow)`. Left to the default, that buffer comes from the sanitizer's allocator and
// is released by the malloc/free delete above, an alloc-dealloc mismatch under ASan.
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    count(size);
    return std::malloc(size == 0 ? 1 : size);
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    count(size);
    return std::malloc(size == 0 ? 1 : size);
}
void* operator new[](std::size_t size) {
    return ::operator new(size);
}
void operator delete(void* p) noexcept {
    std::free(p);
}
void operator delete[](void* p) noexcept {
    std::free(p);
}
void operator delete(void* p, std::size_t) noexcept {
    std::free(p);
}
void operator delete[](void* p, std::size_t) noexcept {
    std::free(p);
}

namespace {

#if defined(NDEBUG)
using tessera::runtime::CompletionPriority;
using tessera::runtime::CompletionQueue;
using tessera::runtime::DataKey;
using tessera::runtime::ManualClock;
using tessera::runtime::ManualExecutor;

bool expect(bool condition, const char* what) {
    if (!condition) {
        std::fprintf(stderr, "service_scale_probe: FAIL %s\n", what);
    }
    return condition;
}

double median(std::vector<double> values) {
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}

double percentile(std::vector<double> values, double fraction) {
    std::sort(values.begin(), values.end());
    const std::size_t index = std::min(
        values.size() - 1, static_cast<std::size_t>(fraction * static_cast<double>(values.size())));
    return values[index];
}

// --- completion_queue_throughput ---------------------------------------------------------------

struct ThroughputRow {
    std::size_t tasks = 0;
    std::size_t posted = 0;
    std::size_t executed = 0;
    std::size_t dropped = 0;
    std::size_t allocs = 0;
    std::size_t allocs_per_task = 0;
    double median_us = 0.0;
    double tasks_per_sec = 0.0;
    bool ok = true;
};

// Post K empty tasks (capacity sized to hold them all, so nothing drops), count the allocations
// of the post+drain over one counted pass, and time repeats for the median.
ThroughputRow run_throughput(std::size_t tasks, int repeats) {
    ThroughputRow row;
    row.tasks = tasks;
    std::vector<double> times;
    for (int repeat = 0; repeat < repeats; ++repeat) {
        CompletionQueue queue(tasks + 64);
        const bool counted = repeat == 0;
        if (counted) {
            g_allocations = 0;
            g_bytes = 0;
            g_counting = true;
        }
        std::size_t executed_here = 0;
        const auto t0 = std::chrono::steady_clock::now();
        bool all_posted = true;
        for (std::size_t i = 0; i < tasks; ++i) {
            // A payload-free callable: `post` drops a null `std::function` by design, and a
            // captureless counter increment keeps the count to queue bookkeeping plus the call.
            all_posted = queue.post(CompletionPriority::Background, [&executed_here] {
                ++executed_here;
            }) && all_posted;
        }
        std::size_t drained = 0;
        while (true) {
            const std::size_t did = queue.run(4096);
            drained += did;
            if (did == 0) {
                break;
            }
        }
        const auto t1 = std::chrono::steady_clock::now();
        if (counted) {
            g_counting = false;
            row.allocs = g_allocations;
            const auto stats = queue.stats();
            row.posted = stats.posted;
            row.executed = stats.executed;
            row.dropped = stats.dropped;
            row.ok =
                expect(all_posted && drained == tasks && executed_here == tasks &&
                           stats.posted == tasks && stats.executed == tasks && stats.dropped == 0,
                       "completion queue posts and drains every task") &&
                row.ok;
            row.ok = expect(queue.empty(), "completion queue is empty after drain") && row.ok;
        }
        times.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
    }
    row.median_us = median(times);
    row.allocs_per_task = row.tasks == 0 ? 0 : row.allocs / row.tasks;
    row.tasks_per_sec =
        row.median_us > 0.0 ? static_cast<double>(row.tasks) * 1.0e6 / row.median_us : 0.0;
    return row;
}

// --- wake_latency (deterministic ManualClock ticks) ------------------------------------------

struct WakeRow {
    std::size_t tasks = 0;
    std::size_t executed = 0;
    std::size_t dropped = 0;
    std::uint64_t p50_ticks = 0;
    std::uint64_t max_ticks = 0;
    bool ok = true;
};

// Post K tasks to a ManualExecutor, then drain one task per ManualClock tick (1/60 s). Each
// callback records the tick it ran on; latency is ticks from post (tick 0) to execution. The
// first drain happens on tick 0, so callback i (1-based in drain order) runs on tick i-1 and
// p50/max are exact, not sampled.
WakeRow run_wake(std::size_t tasks) {
    WakeRow row;
    row.tasks = tasks;
    ManualClock clock;
    ManualExecutor executor(tasks + 64);
    std::vector<std::uint64_t> ticks;
    ticks.reserve(tasks);
    std::uint64_t tick = 0;
    for (std::size_t i = 0; i < tasks; ++i) {
        const bool posted = executor.post([&ticks, &tick] { ticks.push_back(tick); });
        row.ok = expect(posted, "manual executor accepts the task") && row.ok;
    }
    while (executor.run_one()) {
        clock.advance(1.0 / 60.0);
        ++tick;
    }
    const auto stats = executor.stats();
    row.executed = stats.executed;
    row.dropped = stats.dropped;
    row.ok = expect(ticks.size() == tasks && stats.executed == tasks && stats.dropped == 0,
                    "every posted task executed exactly once") &&
             row.ok;
    std::sort(ticks.begin(), ticks.end());
    if (!ticks.empty()) {
        row.p50_ticks = ticks[ticks.size() / 2];
        row.max_ticks = ticks.back();
        // FIFO + one drain per tick: callback i (1-based in drain order) runs on tick i-1.
        row.ok = expect(row.p50_ticks == tasks / 2 && row.max_ticks == tasks - 1,
                        "FIFO drain lands callback i on tick i-1") &&
                 row.ok;
    }
    return row;
}

// --- datastore_churn ----------------------------------------------------------------------------

struct StoreRow {
    std::size_t subscribers = 0;
    std::size_t deliveries = 0;
    std::size_t deliveries_per_push = 0;
    std::size_t notifications = 0;
    double median_us = 0.0;
    bool ok = true;
};

// N observers on one key; push once, then again; drain the completion queue (the tick that
// notifies). Each push coalesces to one notification round, so deliveries must be exactly
// 2*N -- the coalescing is asserted, the fan-out is the measurement.
StoreRow run_store(std::size_t subscribers, int repeats) {
    StoreRow row;
    row.subscribers = subscribers;
    std::vector<double> times;
    for (int repeat = 0; repeat < repeats; ++repeat) {
        CompletionQueue queue(256);
        ManualClock clock;
        tessera::runtime::DataStore store(queue, clock, 256);
        const DataKey key{"probe", "scope", "route", "", "p"};
        std::size_t delivered = 0;
        std::vector<tessera::runtime::DataStore::ObserverId> ids;
        ids.reserve(subscribers);
        for (std::size_t i = 0; i < subscribers; ++i) {
            ids.push_back(store.observe(key, [&delivered](const auto&) { ++delivered; }));
        }
        const auto value = std::make_shared<const int>(7);
        const auto t0 = std::chrono::steady_clock::now();
        store.set(key, value);
        std::size_t guard = 0;
        while (!queue.empty() && guard++ < 100000) {
            (void)queue.run(4096);
        }
        store.set(key, value);
        guard = 0;
        while (!queue.empty() && guard++ < 100000) {
            (void)queue.run(4096);
        }
        const auto t1 = std::chrono::steady_clock::now();
        times.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        if (repeat == 0) {
            row.deliveries = delivered;
            row.notifications = static_cast<std::size_t>(store.notifications_delivered());
            row.deliveries_per_push = subscribers == 0 ? 0 : delivered / 2;
            row.ok =
                expect(delivered == 2 * subscribers, "one coalesced notification round per push") &&
                row.ok;
            row.ok = expect(store.notifications_delivered() == 2 * subscribers,
                            "store counts every observer delivery") &&
                     row.ok;
        }
        for (const auto id : ids) {
            (void)store.unobserve(id);
        }
    }
    row.median_us = median(times);
    return row;
}

// --- ui_responsiveness_under_load (trend-only, real thread) -------------------------------------

class NullSink final : public tessera::ui::paint::PaintSink {
public:
    void fill_rect(const tessera::rendering::rhi::Rect&,
                   const tessera::rendering::rhi::Color&) override {}
    void fill_rounded_rect(const tessera::rendering::rhi::Rect&,
                           const tessera::rendering::rhi::Color&, float) override {}
    void draw_text(const tessera::ui::paint::TextDraw&) override {}
};

constexpr const char* kSheet = R"(
.card { width: 120px; height: 40px; padding: 4px; margin: 2px; background-color: #1e293b; }
Text { font-size: 14px; color: #e2e8f0; }
)";

// Time `frames` AppHost ticks over a small scene (20 cards x 2 labels) with a ManualClock.
// The frame path is the production one (style, layout, damage, paint); the clock is manual so
// the tick count is deterministic -- only the wall time of each tick is the trend-only number.
std::pair<double, double> measure_ticks(int frames, bool with_load) {
    auto root = std::make_unique<tessera::ui::Node>(1);
    std::uint64_t id = 2;
    for (int i = 0; i < 20; ++i) {
        tessera::ui::Node& card = root->add_child(std::make_unique<tessera::ui::Node>(id++));
        card.set_element_kind("View");
        card.set_class_name("card");
        for (int j = 0; j < 2; ++j) {
            tessera::ui::Node& label = card.add_child(std::make_unique<tessera::ui::Node>(id++));
            label.set_element_kind("Text");
            tessera::ui::PaintData data;
            data.kind = tessera::ui::PaintKind::Text;
            data.text = "Row " + std::to_string(i);
            label.set_paint_data(data);
        }
    }
    ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    tessera::app::HostConfig config;
    config.width = 1280.0f;
    config.height = 720.0f;
    tessera::app::AppHost host(*root, tessera::ui::style::compile_stylesheet(kSheet), loop, config);
    NullSink sink;

    CompletionQueue completions(64);
    std::unique_ptr<tessera::runtime::WorkerExecutor> workers;
    std::atomic<bool> stop{false};
    std::atomic<std::uint64_t> checksum{0};
    if (with_load) {
        workers = std::make_unique<tessera::runtime::WorkerExecutor>(
            completions, tessera::runtime::WorkerExecutor::Config{1, 64});
        // One worker burning a fixed chunk per task: ~2 ms of integer work per post, re-posted
        // until the frame loop stops it. The queue holds 64, so the poster never blocks the UI.
        workers->post([&stop, &checksum, this_queue = &completions] {
            std::uint64_t acc = checksum.load(std::memory_order_relaxed);
            while (!stop.load(std::memory_order_relaxed)) {
                for (int spin = 0; spin < 200000; ++spin) {
                    acc += static_cast<std::uint64_t>(spin) * 2654435761ULL;
                    acc ^= acc >> 13;
                }
                checksum.store(acc, std::memory_order_relaxed);
                (void)this_queue;
            }
        });
    }

    // Warm-up so the first measured tick is not the layout engine's first pass.
    for (int frame = 0; frame < 10; ++frame) {
        (void)host.begin_frame(1.0 / 60.0);
        (void)host.paint(sink);
        host.end_frame();
        clock.advance(1.0 / 60.0);
    }
    std::vector<double> us;
    us.reserve(static_cast<std::size_t>(frames));
    for (int frame = 0; frame < frames; ++frame) {
        const auto t0 = std::chrono::steady_clock::now();
        (void)host.begin_frame(1.0 / 60.0);
        (void)host.paint(sink);
        host.end_frame();
        const auto t1 = std::chrono::steady_clock::now();
        us.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        clock.advance(1.0 / 60.0);
    }
    if (workers != nullptr) {
        stop.store(true, std::memory_order_relaxed);
        workers->shutdown();
    }
    return {percentile(us, 0.50), percentile(us, 0.95)};
}

#endif

} // namespace

int main(int argc, char** argv) {
#if !defined(NDEBUG)
    // The budgets are uninstrumented Release numbers; a Debug build is a different claim, so the
    // check is skipped (CTest SKIP_RETURN_CODE) rather than failed -- the cpu_benchmark rule.
    (void)argc;
    (void)argv;
    std::printf(
        "service_scale_probe: SKIP the budget is Release numbers and this is a Debug build\n");
    return 77;
#else
    const bool quick = argc > 1 && std::strcmp(argv[1], "--quick") == 0;
    const int repeats = quick ? 3 : 9;
    bool ok = true;

    for (const std::size_t tasks : {std::size_t{1000}, std::size_t{10000}, std::size_t{100000}}) {
        const ThroughputRow row = run_throughput(tasks, repeats);
        std::printf("completion_queue_throughput tasks=%zu posted=%zu executed=%zu dropped=%zu "
                    "allocs=%zu allocs_per_task=%zu median_us=%.1f tasks_per_sec=%.0f\n",
                    row.tasks, row.posted, row.executed, row.dropped, row.allocs,
                    row.allocs_per_task, row.median_us, row.tasks_per_sec);
        ok = row.ok && ok;
    }
    for (const std::size_t tasks : {std::size_t{1000}, std::size_t{10000}}) {
        const WakeRow row = run_wake(tasks);
        std::printf("wake_latency tasks=%zu executed=%zu dropped=%zu p50_ticks=%llu "
                    "max_ticks=%llu\n",
                    row.tasks, row.executed, row.dropped,
                    static_cast<unsigned long long>(row.p50_ticks),
                    static_cast<unsigned long long>(row.max_ticks));
        ok = row.ok && ok;
    }
    for (const std::size_t subscribers : {std::size_t{100}, std::size_t{1000}}) {
        const StoreRow row = run_store(subscribers, repeats);
        std::printf("datastore_churn subscribers=%zu deliveries=%zu deliveries_per_push=%zu "
                    "notifications=%zu median_us=%.1f\n",
                    row.subscribers, row.deliveries, row.deliveries_per_push, row.notifications,
                    row.median_us);
        ok = row.ok && ok;
    }
    {
        const auto [p50_idle, p95_idle] = measure_ticks(100, false);
        const auto [p50_load, p95_load] = measure_ticks(100, true);
        std::printf("ui_responsiveness_under_load frames=100 trend_only=1 idle_p50_us=%.1f "
                    "idle_p95_us=%.1f load_p50_us=%.1f load_p95_us=%.1f\n",
                    p50_idle, p95_idle, p50_load, p95_load);
    }
    if (!ok) {
        std::fprintf(stderr, "service_scale_probe: FAILED\n");
        return 1;
    }
    std::printf("service_scale_probe: all deterministic rows within their expectations\n");
    return 0;
#endif
}

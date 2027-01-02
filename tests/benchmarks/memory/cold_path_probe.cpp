// SPDX-License-Identifier: MIT
//
// Cold-path fences (Campaign Phase 2): the pinned steady-state probes guard the warm frame, but
// the paths a user actually feels -- the first presented frame, a structural change, a theme
// switch, the first paint of a new style generation -- had no regression fence, so an optimisation
// could silently push its cost there. This probe pins those four rows on the frame_alloc scene
// (4 000 cards x (card + 2 labels) + root = 12 001 nodes, the 12k class of cpu_benchmark) and
// gates them against tests/golden/perf/cold_path_budget.json, which the probe READS (`argv[1]`);
// there is no second copy of any number in this binary.
//
// Rows (each window is begin_frame + paint + end_frame unless noted):
//   cold_first_frame       the first presented frame of a fresh host: allocs/bytes, style nodes
//                          resolved, layout-input nodes, painted nodes.
//   structural_churn       one filter-style shape change at 3x frame_alloc_probe's
//                          structural-toggle row (9 nodes instead of 3, inserted under one card
//                          with the public add_child/remove_child ops the list runtime uses),
//                          measured as the insert frame and the remove frame: allocs/bytes plus
//                          the whole-tree walk counters (ui::perf deltas, in-process).
//   theme_switch           set_theme("dark") + the frame it forces: allocs/bytes and restyled
//                          nodes (style_nodes_resolved delta, cascade generation +1).
//   cache_cold_paint       the paint slice of that same generation-change frame (the paint cache
//                          was just invalidated, so every record is cold), counted over its own
//                          paint()+end_frame() window inside the frame: paint allocs/bytes,
//                          paint-cache misses, painted nodes, paint-phase ms.
//
// The landing numbers are themselves a finding: cold_first_frame costs 168 865 allocs / 27.99 MB on
// the 12 001-node scene and theme_switch 40 897 allocs / 8.45 MB, while both structural-churn
// frames stay cheap in allocations (391 / 49) but the insert frame moves 4.22 MB in 391 blocks.
// The ms here are this thread's CPU time where the OS gives it (so a preempted run on a loaded
// machine is not billed), else wall time, and trend-only; the deterministic rows are exact per
// binary.
//
// Deterministic rows (alloc/byte counts, ui::perf counter deltas, paint-cache miss counts) are
// exact per binary and gated with <= against the JSON; a decrease is an improvement and means the
// JSON should be re-pinned down in the same commit that caused it. Semantic counters (nodes
// resolved/visited/painted) are lane-independent and share one exact key; allocation/byte block
// counts are the lane-varying quantity (the alloc_budget.json rule), so those keys carry a
// _gcc/_msvc/_libcxx suffix the probe selects. The _msvc values at landing are a PROVISIONAL 1.25x
// allowance over the GCC measurement, not a measurement: the first MSVC run must re-pin them
// exact (the probe always prints measured-vs-budget).
//
// Usage: cold_path_probe [budget.json]   (no path: print rows, gate nothing)
// In a Debug build the probe exits 77 (CTest SKIP_RETURN_CODE) -- the cpu_benchmark rule copied
// exactly: the budgets are uninstrumented Release numbers.

// GCC at -O3 inlines the replaced operator new/delete pair into std::make_unique and then flags the
// free() inside our operator delete; the pair is intentionally malloc/free. Same suppression, and
// the same reason, as frame_alloc_probe.cpp / alloc_per_frame_tests.cpp.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

#include "cold_path_budget.hpp"
#include "frame_alloc_scene.hpp"
#include "tessera/app/host.hpp"
#include "tessera/detail/aligned_alloc.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/theme/theme_asset.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <memory>
#include <new>
#include <string>
#include <string_view>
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

// The counting operator new copied from alloc_per_frame_tests.cpp (lines 67-112 of the original).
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
using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::ui::Node;
using tessera::ui::paint::TextDraw;
namespace perf = tessera::ui::perf;

// 4 000 cards = 12 001 nodes (root + card + 2 labels per card): the >=3 000-node floor and the
// 12k class of cpu_benchmark's first frame.
constexpr int kCards = 4000;
// frame_alloc_probe's structural-toggle row moves 3 nodes; this row moves 9 (>=3x).
constexpr int kChurnNodes = 9;

// The frame_alloc sheet, with the card background reading the theme token so a theme switch is a
// real restyle (app_host_theme_tests' pattern), not only a generation bump.
constexpr const char* kSheet = R"(
.card { width: 120px; height: 40px; padding: 4px; margin: 2px; background-color: var(--color-bg); }
.card.hot { background-color: #334155; }
Text { font-size: 14px; color: #e2e8f0; }
)";

constexpr std::string_view kThemeJson = R"({
  "schemaVersion": 1,
  "start": "light",
  "themes": {
    "light": { "--color-bg": "#1e293b" },
    "dark":  { "--color-bg": "#020617" }
  }
})";

class CountingSink final : public tessera::ui::paint::PaintSink {
public:
    void fill_rect(const Rect&, const Color&) override {
        ++commands;
    }
    void fill_rounded_rect(const Rect&, const Color&, float) override {
        ++commands;
    }
    void draw_text(const TextDraw&) override {
        ++commands;
    }
    std::size_t commands = 0;
};

// One measured frame: allocation/byte counts, ms, and what the in-process counters moved.
struct RowRun {
    std::size_t allocs = 0;
    std::size_t bytes = 0;
    double ms = 0.0;
    std::size_t paint_allocs = 0; // the paint()+end_frame() window within the frame
    std::size_t paint_bytes = 0;
    double paint_ms = 0.0;
    perf::CounterSnapshot perf{};
    std::uint64_t cache_misses = 0;
    std::uint64_t paint_cache_misses = 0; // misses moved during the paint window alone
    std::uint64_t cache_invalidations = 0;
    std::size_t painted_nodes = 0; // FramePaint.stats.nodes of the row's paint
    std::size_t sink_commands = 0;
};

void counting_begin() {
    g_allocations = 0;
    g_bytes = 0;
    g_counting = true;
}

struct AllocCount {
    std::size_t allocs = 0;
    std::size_t bytes = 0;
};

AllocCount counting_end() {
    g_counting = false;
    return {g_allocations, g_bytes};
}

[[nodiscard]] std::uint64_t perf_at(const perf::CounterSnapshot& snap, perf::Counter counter) {
    return snap[static_cast<std::size_t>(counter)];
}

void check_row(const char* row, const RowRun& run) {
    const std::string prefix = std::string(row) + ".";
    cold_path::check_le(prefix + "allocs_" + cold_path::kLane + "_max",
                        static_cast<double>(run.allocs));
    cold_path::check_le(prefix + "bytes_" + cold_path::kLane + "_max",
                        static_cast<double>(run.bytes));
    cold_path::check_le(prefix + "ms_max", run.ms);
}

// The paint-window half of a frame run (cache_cold_paint): its own alloc/byte keys and its own
// wall budget, plus the paint-cache misses the cold paint paid.
void check_paint_row(const char* row, const RowRun& run) {
    const std::string prefix = std::string(row) + ".";
    cold_path::check_le(prefix + "allocs_" + cold_path::kLane + "_max",
                        static_cast<double>(run.paint_allocs));
    cold_path::check_le(prefix + "bytes_" + cold_path::kLane + "_max",
                        static_cast<double>(run.paint_bytes));
    cold_path::check_le(prefix + "ms_max", run.paint_ms);
    cold_path::check_le(prefix + "paint_cache_misses_max",
                        static_cast<double>(run.paint_cache_misses));
}

void print_paint_row(const char* row, const RowRun& run) {
    std::printf("%s allocs=%zu bytes=%zu ms=%.3f paint_cache_misses=%llu painted=%zu "
                "sink_commands=%zu\n",
                row, run.paint_allocs, run.paint_bytes, run.paint_ms,
                static_cast<unsigned long long>(run.paint_cache_misses), run.painted_nodes,
                run.sink_commands);
    std::fflush(stdout);
}

void print_row(const char* row, const RowRun& run) {
    std::printf(
        "%s allocs=%zu bytes=%zu ms=%.3f style_nodes_resolved=%llu layout_input_nodes=%llu "
        "style_tree_rebuild=%llu whole_walk_sync=%llu paint_nodes=%llu cache_misses=%llu "
        "paint_cache_misses=%llu cache_invalidations=%llu painted=%zu sink_commands=%zu\n",
        row, run.allocs, run.bytes, run.ms,
        static_cast<unsigned long long>(perf_at(run.perf, perf::Counter::StyleNodesResolved)),
        static_cast<unsigned long long>(perf_at(run.perf, perf::Counter::LayoutInputNodes)),
        static_cast<unsigned long long>(perf_at(run.perf, perf::Counter::StyleTreeRebuild)),
        static_cast<unsigned long long>(perf_at(run.perf, perf::Counter::WholeWalkSync)),
        static_cast<unsigned long long>(perf_at(run.perf, perf::Counter::PaintNodes)),
        static_cast<unsigned long long>(run.cache_misses),
        static_cast<unsigned long long>(run.paint_cache_misses),
        static_cast<unsigned long long>(run.cache_invalidations), run.painted_nodes,
        run.sink_commands);
    std::fflush(stdout);
}

// The frame runs on this thread, so its CPU time is the frame's cost; wall time also counts
// whatever else the machine ran in the middle of it. Windows keeps wall time: its thread times are
// too coarse.
double frame_clock_ms() {
#if defined(CLOCK_THREAD_CPUTIME_ID)
    timespec now{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now);
    return static_cast<double>(now.tv_sec) * 1e3 + static_cast<double>(now.tv_nsec) / 1e6;
#else
    return std::chrono::duration<double, std::milli>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
#endif
}

// One counted host frame (begin_frame + paint + end_frame). `before`/`after` are the ui::perf
// snapshots bracketing the window; the paint-cache counters are differenced the same way. The
// paint phase (paint + end_frame, frame_alloc_probe's paint share) is counted and timed as its
// own window inside the frame, so cache_cold_paint can be the paint slice alone rather than a
// second attribution of the whole frame.
RowRun run_frame(tessera::app::AppHost& host, CountingSink& sink) {
    RowRun run;
    const perf::CounterSnapshot before = perf::snapshot();
    const auto cache_before = host.paint_cache_stats();
    counting_begin();
    const double t0 = frame_clock_ms();
    const tessera::app::HostFrame hf = host.begin_frame(1.0 / 60.0);
    const AllocCount begin_totals = counting_end();
    const auto cache_mid = host.paint_cache_stats();
    counting_begin();
    const double tp0 = frame_clock_ms();
    const tessera::ui::frame::FramePaint fp = host.paint(sink);
    host.end_frame();
    run.paint_ms = frame_clock_ms() - tp0;
    const AllocCount paint_totals = counting_end();
    run.ms = frame_clock_ms() - t0;
    const perf::CounterSnapshot after = perf::snapshot();
    const auto cache_after = host.paint_cache_stats();
    run.allocs = begin_totals.allocs + paint_totals.allocs;
    run.bytes = begin_totals.bytes + paint_totals.bytes;
    run.paint_allocs = paint_totals.allocs;
    run.paint_bytes = paint_totals.bytes;
    run.perf = perf::delta(before, after);
    run.cache_misses = cache_after.misses - cache_before.misses;
    run.cache_invalidations = cache_after.invalidations - cache_before.invalidations;
    run.paint_cache_misses = cache_after.misses - cache_mid.misses;
    run.painted_nodes = fp.stats.nodes;
    run.sink_commands = sink.commands;
    sink.commands = 0;
    (void)hf;
    return run;
}

#endif

} // namespace

int main(int argc, char** argv) {
#if !defined(NDEBUG)
    // The budgets are uninstrumented Release numbers; a Debug build is a different claim, so the
    // check is skipped (CTest SKIP_RETURN_CODE) rather than failed -- the cpu_benchmark rule.
    (void)argc;
    (void)argv;
    std::printf("cold_path_probe: SKIP the budget is Release numbers and this is a Debug build\n");
    return 77;
#else
    if (argc > 1) {
        static const std::map<std::string, double> budget = cold_path::load_budget(argv[1]);
        if (budget.empty()) {
            std::fprintf(stderr, "cold_path_probe: cannot read the budget %s\n", argv[1]);
            return 2;
        }
        cold_path::g_budget = &budget;
    }

    frame_alloc::Scene scene(kCards);
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    tessera::app::HostConfig config;
    config.width = 1280.0f;
    config.height = 720.0f;
    tessera::app::AppHost host(*scene.root, tessera::ui::style::compile_stylesheet(kSheet), loop,
                               config);
    CountingSink sink;

    // The theme asset is development-path setup (parse + serialize), done uncounted here exactly
    // as app_host_theme_tests does it; registering it applies the `light` start theme before the
    // first frame, so the cold frame already resolves var(--color-bg).
    const auto parsed_theme = tessera::ui::style::parse_theme_asset(kThemeJson);
    cold_path::check_true(parsed_theme.has_value(), "the fixture theme parses");
    if (!parsed_theme) {
        return 1;
    }
    host.register_embedded_theme(tessera::ui::style::serialize_theme_asset(*parsed_theme));
    cold_path::check_true(host.active_theme() == "light",
                          "registration applies the light start theme");

    const std::size_t node_count = 1 + scene.cards.size() * 3;
    std::printf("cold_path_probe: %d cards, %zu nodes, lane=%s\n", kCards, node_count,
                cold_path::kLane);

    // Startup's registrations resolve their one cascade on first read. Read it here, uncounted:
    // the row fences the frame, and its budget was measured with the cascade already resolved.
    cold_path::check_true(host.cascade_generation() > 0, "the startup cascade resolves");

    // Row 1: cold_first_frame -- the first presented frame of this host, nothing warmed.
    {
        const RowRun run = run_frame(host, sink);
        print_row("cold_first_frame", run);
        check_row("cold_first_frame", run);
        cold_path::check_le(
            "cold_first_frame.style_nodes_resolved_max",
            static_cast<double>(perf_at(run.perf, perf::Counter::StyleNodesResolved)));
        cold_path::check_le(
            "cold_first_frame.layout_input_nodes_max",
            static_cast<double>(perf_at(run.perf, perf::Counter::LayoutInputNodes)));
        cold_path::check_le("cold_first_frame.paint_nodes_max",
                            static_cast<double>(perf_at(run.perf, perf::Counter::PaintNodes)));
        cold_path::check_true(run.painted_nodes > 0, "the cold frame presented a paint");
    }

    // Row 2: structural_churn -- insert kChurnNodes text nodes under the first card (uncounted
    // setup, the public scene ops), then measure the frame that sees the new shape; remove them
    // and measure that frame too. The scene is back to its steady shape afterwards.
    std::vector<std::unique_ptr<Node>> held;
    {
        Node& parent = *scene.cards[0];
        for (int i = 0; i < kChurnNodes; ++i) {
            Node& added = parent.add_child(std::make_unique<Node>(scene.next_id++));
            added.set_element_kind("Text");
            added.set_paint_data(frame_alloc::text_payload("Added churn " + std::to_string(i)));
        }
        const RowRun run = run_frame(host, sink);
        print_row("structural_churn_insert", run);
        check_row("structural_churn_insert", run);
        cold_path::check_le(
            "structural_churn_insert.layout_input_nodes_max",
            static_cast<double>(perf_at(run.perf, perf::Counter::LayoutInputNodes)));
        cold_path::check_le(
            "structural_churn_insert.style_nodes_resolved_max",
            static_cast<double>(perf_at(run.perf, perf::Counter::StyleNodesResolved)));
    }
    {
        Node& parent = *scene.cards[0];
        // The churn nodes are the card's last kChurnNodes children, in insertion order.
        for (int i = 0; i < kChurnNodes; ++i) {
            Node& added = *parent.children().back();
            held.push_back(parent.remove_child(added));
        }
        const RowRun run = run_frame(host, sink);
        print_row("structural_churn_remove", run);
        check_row("structural_churn_remove", run);
        cold_path::check_le(
            "structural_churn_remove.layout_input_nodes_max",
            static_cast<double>(perf_at(run.perf, perf::Counter::LayoutInputNodes)));
        cold_path::check_le(
            "structural_churn_remove.style_nodes_resolved_max",
            static_cast<double>(perf_at(run.perf, perf::Counter::StyleNodesResolved)));
    }

    // Rows 3+4: theme_switch and cache_cold_paint share one physical frame -- set_theme rebuilds
    // the cascade (counted in theme_switch.allocs) and the frame it forces paints with a freshly
    // invalidated paint cache (cache_cold_paint is that frame's paint slice, counted separately).
    {
        const perf::CounterSnapshot before = perf::snapshot();
        const auto cache_before = host.paint_cache_stats();
        const std::uint64_t generation_before = host.cascade_generation();

        counting_begin();
        const bool switched = host.set_theme("dark");
        const AllocCount switch_totals = counting_end();
        cold_path::check_true(switched, "set_theme(dark) switches");
        cold_path::check_true(host.cascade_generation() == generation_before + 1,
                              "the switch re-resolves the cascade exactly once");

        const RowRun frame = run_frame(host, sink);
        const perf::CounterSnapshot after = perf::snapshot();
        const auto cache_after = host.paint_cache_stats();

        RowRun theme_run;
        theme_run.allocs = switch_totals.allocs + frame.allocs;
        theme_run.bytes = switch_totals.bytes + frame.bytes;
        theme_run.ms = frame.ms;
        theme_run.perf = perf::delta(before, after);
        theme_run.cache_misses = cache_after.misses - cache_before.misses;
        theme_run.cache_invalidations = cache_after.invalidations - cache_before.invalidations;
        theme_run.painted_nodes = frame.painted_nodes;
        theme_run.sink_commands = frame.sink_commands;
        print_row("theme_switch", theme_run);
        check_row("theme_switch", theme_run);
        cold_path::check_le(
            "theme_switch.style_nodes_resolved_max",
            static_cast<double>(perf_at(theme_run.perf, perf::Counter::StyleNodesResolved)));
        cold_path::check_le(
            "theme_switch.layout_input_nodes_max",
            static_cast<double>(perf_at(theme_run.perf, perf::Counter::LayoutInputNodes)));
        cold_path::check_true(theme_run.cache_invalidations > 0,
                              "the switch invalidates the paint cache");

        // cache_cold_paint: the paint slice of the same switch frame, from run_frame's own
        // paint-window accounting (paint + end_frame), with the paint cache cold because
        // set_theme invalidated it. Its allocation keys are separate from theme_switch's.
        print_paint_row("cache_cold_paint", frame);
        check_paint_row("cache_cold_paint", frame);
        cold_path::check_le("cache_cold_paint.paint_cache_misses_max",
                            static_cast<double>(frame.paint_cache_misses));
        cold_path::check_true(frame.paint_cache_misses > 0, "the cold paint paid cache misses");
    }

    if (!cold_path::g_ok) {
        std::fprintf(stderr, "cold_path_probe: FAILED\n");
        return 1;
    }
    std::printf("cold_path_probe: all rows within budget\n");
    return 0;
#endif
}

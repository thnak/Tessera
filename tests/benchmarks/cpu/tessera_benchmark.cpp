// SPDX-License-Identifier: MIT
//
// tessera_benchmark: the GPU-free CPU benchmark of issue #241. It drives a headless frame loop over
// the deterministic 12 000-node reference scene (style, Yoga layout, scene-style sync, damage,
// paint), records every paint command into draw lists through the null RHI, and prints a table that
// CTest's log keeps for the trend. Times are median/p95 over N runs after warm-up; the committed
// budget in `tests/golden/perf/cpu_benchmark.txt` is an order-of-magnitude detector, not a speed
// ranking.
//
// No GPU, no window, no font, no wall-clock-dependent output: the text measurer is the engine's
// deterministic stub, the render target and pipeline are null-RHI objects, and the only clock used
// is the measurement clock itself.

#include "benchmark_budget.hpp"
#include "benchmark_fixture.hpp"
#include "benchmark_profile.hpp"
#include "benchmark_walk.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

namespace benchmark = tessera::benchmark;

// Trigger of docs/design/performance.md section 9.1: revisit the single-threaded decision when
// paint exceeds about 4 ms or 30% of the 60 Hz frame budget at 10k nodes.
constexpr double kPaintTriggerMs = 4.0;
constexpr double kFrameBudgetMs = 1000.0 / 60.0;
// CTest SKIP_RETURN_CODE of the cpu_benchmark test (tests/benchmarks/cpu/CMakeLists.txt).
[[maybe_unused]] constexpr int kSkipExitCode = 77;

[[nodiscard]] bool within(const char* what, double value, std::uint64_t budget) {
    if (value <= static_cast<double>(budget)) {
        return true;
    }
    std::fprintf(stderr, "cpu_benchmark: %s %.1f exceeds the committed budget %llu\n", what, value,
                 static_cast<unsigned long long>(budget));
    return false;
}

[[nodiscard]] bool within(const char* what, std::size_t value, std::uint64_t budget) {
    return within(what, static_cast<double>(value), budget);
}

[[nodiscard]] const char* compiler_name() {
#if defined(_MSC_VER)
    return "MSVC";
#elif defined(__clang__)
    return "Clang";
#elif defined(__GNUC__)
    return "GCC";
#else
    return "unknown compiler";
#endif
}

[[nodiscard]] const char* platform_name() {
#if defined(_WIN32)
    return "Windows";
#elif defined(__linux__)
    return "Linux";
#else
    return "unknown platform";
#endif
}

[[nodiscard]] const char* build_name() {
#if defined(NDEBUG)
    return "Release";
#else
    return "Debug";
#endif
}

// Accumulates the per-run counters (deterministic, so the maximum is the reported value).
void accumulate(benchmark::Totals& totals, const benchmark::Measurement& sample) {
    totals.damage_rects =
        std::max({totals.damage_rects, sample.damage_rects_full, sample.damage_rects_text,
                  sample.damage_rects_container, sample.damaged_damage_rects});
    totals.draw_calls = std::max(totals.draw_calls, sample.draw_calls);
    totals.quads = std::max(totals.quads, sample.quads);
    totals.quads_culled = std::max(totals.quads_culled, sample.quads_culled);
    totals.damaged_quads = std::max(totals.damaged_quads, sample.damaged_quads);
    totals.damaged_quads_culled =
        std::max(totals.damaged_quads_culled, sample.damaged_quads_culled);
    totals.damaged_draw_calls = std::max(totals.damaged_draw_calls, sample.damaged_draw_calls);
    totals.damaged_damage_rects =
        std::max(totals.damaged_damage_rects, sample.damaged_damage_rects);
    totals.damaged_paint_nodes = std::max(totals.damaged_paint_nodes, sample.damaged_paint_nodes);
    totals.damaged_culled_nodes =
        std::max(totals.damaged_culled_nodes, sample.damaged_culled_nodes);
    totals.damaged_culled_subtrees =
        std::max(totals.damaged_culled_subtrees, sample.damaged_culled_subtrees);
    totals.damaged_partial = totals.damaged_partial || sample.damaged_partial;
    totals.primitives = std::max(totals.primitives, sample.primitives);
    totals.text_runs = std::max(totals.text_runs, sample.text_runs);
    totals.images = std::max(totals.images, sample.images);
    totals.paint_nodes = std::max(totals.paint_nodes, sample.paint_nodes);
    totals.glass_backdrops = std::max(totals.glass_backdrops, sample.glass_backdrops);
}

// The budget check: the reference scene's timings and counters against the committed budget.
// Unused in a Debug build, where main skips it.
[[maybe_unused]] int run_budget_check(const char* budget_path) {
    benchmark::Budget budget;
    if (!benchmark::load_budget(budget_path, budget)) {
        std::fprintf(stderr, "cpu_benchmark: cannot read the budget %s\n", budget_path);
        return 2;
    }
    if (budget.nodes != benchmark::kBenchmarkNodes) {
        std::fprintf(stderr, "cpu_benchmark: the budget expects %llu nodes, the scene builds %zu\n",
                     static_cast<unsigned long long>(budget.nodes), benchmark::kBenchmarkNodes);
        return 2;
    }

    std::printf("cpu_benchmark: scene %zu nodes, %gx%g logical px @1x, null RHI, text stub\n",
                benchmark::kBenchmarkNodes, static_cast<double>(benchmark::kBenchmarkWidth),
                static_cast<double>(benchmark::kBenchmarkHeight));
    std::printf("cpu_benchmark: machine %s, %u logical cores, %s, %s\n", platform_name(),
                std::thread::hardware_concurrency(), compiler_name(), build_name());
    std::printf("cpu_benchmark: %llu measured runs after %llu warm-up runs\n",
                static_cast<unsigned long long>(budget.runs),
                static_cast<unsigned long long>(budget.warmup_runs));

    for (std::uint64_t run = 0; run < budget.warmup_runs; ++run) {
        benchmark::Fixture fixture;
        (void)fixture.measure();
    }

    std::vector<double> first_style_layout;
    std::vector<double> full_paint;
    std::vector<double> layout_paint_text;
    std::vector<double> layout_paint_container;
    std::vector<double> glass_paint;
    std::vector<double> repeat_paint;
    std::vector<double> damaged_paint;
    std::vector<double> phase_tick, phase_styles, phase_input, phase_engine, phase_apply,
        phase_sync, phase_finish;
    benchmark::Totals totals;
    for (std::uint64_t run = 0; run < budget.runs; ++run) {
        benchmark::Fixture fixture;
        if (fixture.nodes() != benchmark::kBenchmarkNodes) {
            std::fprintf(stderr, "cpu_benchmark: the scene built %zu nodes, expected %zu\n",
                         fixture.nodes(), benchmark::kBenchmarkNodes);
            return 1;
        }
        const benchmark::Measurement sample = fixture.measure();
        first_style_layout.push_back(sample.first_style_layout_ms);
        full_paint.push_back(sample.full_paint_ms);
        layout_paint_text.push_back(sample.layout_paint_text_ms);
        layout_paint_container.push_back(sample.layout_paint_container_ms);
        glass_paint.push_back(sample.glass_paint_ms);
        repeat_paint.push_back(sample.repeat_paint_ms);
        damaged_paint.push_back(sample.damaged_paint_ms);
        phase_tick.push_back(sample.text_phases.tick_ms);
        phase_styles.push_back(sample.text_phases.styles_ms);
        phase_input.push_back(sample.text_phases.layout_input_ms);
        phase_engine.push_back(sample.text_phases.layout_engine_ms);
        phase_apply.push_back(sample.text_phases.apply_layout_ms);
        phase_sync.push_back(sample.text_phases.sync_style_ms);
        phase_finish.push_back(sample.text_phases.finish_ms);
        accumulate(totals, sample);
    }
    const benchmark::Percentiles first = benchmark::summarize(std::move(first_style_layout));
    const benchmark::Percentiles paint = benchmark::summarize(std::move(full_paint));
    const benchmark::Percentiles text = benchmark::summarize(std::move(layout_paint_text));
    const auto median_of = [](std::vector<double> values) {
        return benchmark::summarize(std::move(values)).median;
    };
    const double ph_tick = median_of(phase_tick), ph_styles = median_of(phase_styles),
                 ph_input = median_of(phase_input), ph_engine = median_of(phase_engine),
                 ph_apply = median_of(phase_apply), ph_sync = median_of(phase_sync),
                 ph_finish = median_of(phase_finish);
    const benchmark::Percentiles container =
        benchmark::summarize(std::move(layout_paint_container));
    const benchmark::Percentiles glass = benchmark::summarize(std::move(glass_paint));
    const benchmark::Percentiles repeated = benchmark::summarize(std::move(repeat_paint));
    const benchmark::Percentiles damaged = benchmark::summarize(std::move(damaged_paint));

    std::printf("cpu_benchmark: metric                              median      p95    budget\n");
    std::printf("cpu_benchmark: first style+layout (ms)       %10.2f %8.2f %8llu\n", first.median,
                first.p95, static_cast<unsigned long long>(budget.max_first_style_layout_ms));
    std::printf("cpu_benchmark: full paint to draw lists (ms) %10.2f %8.2f %8llu\n", paint.median,
                paint.p95, static_cast<unsigned long long>(budget.max_full_paint_ms));
    std::printf("cpu_benchmark: layout+paint, one text (ms)   %10.2f %8.2f %8llu\n", text.median,
                text.p95, static_cast<unsigned long long>(budget.max_layout_paint_text_ms));
    std::printf("cpu_benchmark: layout+paint, one size (ms)   %10.2f %8.2f %8llu\n",
                container.median, container.p95,
                static_cast<unsigned long long>(budget.max_layout_paint_container_ms));
    std::printf("cpu_benchmark: full paint, clean repeat (ms)  %10.2f %8.2f %8s\n", repeated.median,
                repeated.p95, "-");
    std::printf("cpu_benchmark: full paint, glass bar (ms)    %10.2f %8.2f %8llu\n", glass.median,
                glass.p95, static_cast<unsigned long long>(budget.max_glass_paint_ms));
    std::printf("cpu_benchmark: paint of one damaged frame (ms) %10.2f %8.2f %8llu\n",
                damaged.median, damaged.p95,
                static_cast<unsigned long long>(budget.max_damaged_paint_ms));
    std::printf("cpu_benchmark: glass backdrops per glass frame %zu (budget %llu)\n",
                totals.glass_backdrops, static_cast<unsigned long long>(budget.glass_backdrops));
    std::printf("cpu_benchmark: damage rects (max of the four frames) %zu (budget %llu)\n",
                totals.damage_rects, static_cast<unsigned long long>(budget.max_damage_rects));
    std::printf("cpu_benchmark: draw calls %zu, quads %zu, draw-list primitives %zu\n",
                totals.draw_calls, totals.quads, totals.primitives);
    std::printf("cpu_benchmark: quads culled before staging %zu (of %zu produced)\n",
                totals.quads_culled, totals.quads + totals.quads_culled);
    std::printf("cpu_benchmark: damaged frame: quads %zu (culled %zu of %zu produced), draw calls "
                "%zu, rects %zu\n",
                totals.damaged_quads, totals.damaged_quads_culled,
                totals.damaged_quads + totals.damaged_quads_culled, totals.damaged_draw_calls,
                totals.damaged_damage_rects);
    // Paint-pass culling (issue #487): the deterministic node counts of that same damaged paint.
    // The budget is what fails if the traversal regresses to the whole tree.
    std::printf("cpu_benchmark: damaged frame: nodes painted %zu (budget %llu), culled %zu, culled "
                "subtrees %zu\n",
                totals.damaged_paint_nodes,
                static_cast<unsigned long long>(budget.max_damaged_paint_nodes),
                totals.damaged_culled_nodes, totals.damaged_culled_subtrees);
    // Where the one-text-change frame goes (a breakdown, not a gate), medians in ms.
    std::printf(
        "cpu_benchmark: text-change frame phases (ms): tick %.2f, styles %.2f, layout input "
        "%.2f, layout engine %.2f, apply layout %.2f, sync style %.2f, finish %.2f\n",
        ph_tick, ph_styles, ph_input, ph_engine, ph_apply, ph_sync, ph_finish);
    std::printf("cpu_benchmark: text runs %zu (stub metrics, not rasterized), image draws %zu\n",
                totals.text_runs, totals.images);
    std::printf("cpu_benchmark: nodes painted by the full pass %zu (budget %llu)\n",
                totals.paint_nodes, static_cast<unsigned long long>(budget.max_full_paint_nodes));

    const double trigger_ms = std::min(kPaintTriggerMs, kFrameBudgetMs * 0.30);
    std::printf("cpu_benchmark: paint trigger: median %.2f ms vs %.2f ms -> %s\n", paint.median,
                trigger_ms,
                paint.median > trigger_ms ? "TRIGGERED (record on issue #241)" : "not triggered");

    bool ok = true;
    ok = within("first style+layout ms", first.median, budget.max_first_style_layout_ms) && ok;
    ok = within("full paint ms", paint.median, budget.max_full_paint_ms) && ok;
    ok = within("layout+paint text ms", text.median, budget.max_layout_paint_text_ms) && ok;
    ok = within("layout+paint container ms", container.median,
                budget.max_layout_paint_container_ms) &&
         ok;
    ok = within("glass paint ms", glass.median, budget.max_glass_paint_ms) && ok;
    // The damaged row only means anything through the partial path: a fallback to a full redraw
    // would report the full-paint counters under a damaged-looking label.
    if (!totals.damaged_partial) {
        std::fprintf(stderr,
                     "cpu_benchmark: the damaged scenario fell back to a full redraw, so its "
                     "counters do not describe a partial paint\n");
        ok = false;
    }
    ok = within("damaged paint ms", damaged.median, budget.max_damaged_paint_ms) && ok;
    ok =
        within("damaged paint nodes", totals.damaged_paint_nodes, budget.max_damaged_paint_nodes) &&
        ok;
    ok = within("damaged quads", totals.damaged_quads, budget.max_damaged_quads) && ok;
    // Issue #257: a full repaint culls to the viewport, so only the visible part of the tree
    // resolves a style. A regression to the whole 12 000-node walk fails here, not only on time.
    ok = within("full paint nodes", totals.paint_nodes, budget.max_full_paint_nodes) && ok;
    // The counter is exact: the glass scenario has one glass node, and a frame that stops
    // compositing it (a fallback silently taking over) is a regression, not noise.
    if (totals.glass_backdrops != budget.glass_backdrops) {
        std::fprintf(stderr, "cpu_benchmark: glass backdrops %zu, the budget expects %llu\n",
                     totals.glass_backdrops,
                     static_cast<unsigned long long>(budget.glass_backdrops));
        ok = false;
    }
    ok = within("damage rects", totals.damage_rects, budget.max_damage_rects) && ok;
    ok = within("draw calls", totals.draw_calls, budget.max_draw_calls) && ok;
    ok = within("quads", totals.quads, budget.max_quads) && ok;
    ok = within("draw-list primitives", totals.primitives, budget.max_primitives) && ok;
    if (!ok) {
        return 1;
    }
    std::printf("cpu_benchmark: ok\n");
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    // `--walk [rounds]`: the scene-walk report (no budget, never fails); see benchmark_walk.hpp.
    if (argc >= 2 && std::string_view(argv[1]) == "--walk") {
        return benchmark::run_scene_walk(argc >= 3 ? std::atoi(argv[2]) : 15);
    }
    // `--stage-profile [...]`: the per-stage frame profile of every reference scene
    // (benchmark_profile.hpp); `--profile-check` is its deterministic ctest.
    if (argc >= 2 && std::string_view(argv[1]) == "--stage-profile") {
        return benchmark::run_stage_profile(argc, argv);
    }
    if (argc >= 2 && std::string_view(argv[1]) == "--profile-check") {
        return benchmark::run_profile_check();
    }
    // `--profile [rounds]`: the one-text-change frame in a loop, for a sampling profiler. No
    // budget.
    if (argc >= 2 && std::string_view(argv[1]) == "--profile") {
        const std::size_t rounds = argc >= 3 ? static_cast<std::size_t>(std::atoi(argv[2])) : 400;
        benchmark::Fixture fixture;
        const double mean_ms = fixture.run_text_frames(rounds);
        std::printf("cpu_benchmark: profile loop, %zu text-change frames, mean %.3f ms\n", rounds,
                    mean_ms);
        return 0;
    }
    if (argc < 2) {
        std::fprintf(stderr, "usage: tessera_benchmark <tests/golden/perf/cpu_benchmark.txt>\n");
        return 2;
    }
#if defined(NDEBUG)
    return run_budget_check(argv[1]);
#else
    // The budgets are uninstrumented Release timings; a Debug build is a different claim, so the
    // check is skipped (CTest SKIP_RETURN_CODE) rather than failed.
    std::printf("cpu_benchmark: SKIP the budget is Release timings and this is a Debug build\n");
    return kSkipExitCode;
#endif
}

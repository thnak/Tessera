// SPDX-License-Identifier: MIT
//
// Evaluator benchmark and bytecode-VM threshold (ADR-140 section 5, issue #1802).
//
// Measures, for the reference corpus (the genui-spike fixtures plus the model-written and
// server-shipped widget samples), the cost and heap allocation of:
//   * one update: an Instance::build() (evaluator-driven scene evaluation, build and layout),
//   * one handler: one Evaluator::run() over the component's non-parameterised handlers,
// against the 120 Hz frame budget (1000 / 120 = 8.333 ms). The per-frame figure adds the update
// and the worst handler of one unit, which is one interaction frame: click -> handler -> rebuild
// -> layout. A unit whose figure exceeds the frame budget crosses the bytecode-VM threshold.
//
// The allocation counts come from a replaced global operator new/delete inside this executable
// (the probe convention of tests/benchmarks/memory). Timings are median microseconds; allocation
// counts are exact and deterministic after one warm-up build. Never registered with ctest: the
// numbers are evidence, not an assertion.
//
// Command (Release, from the repo root after building the target):
//   genui_eval_bench [runs]
// Reproduce:
//   cmake --preset release -B build-rel
//   cmake --build build-rel -j 4 --target genui_eval_bench
//   taskset -c 3 build-rel/tools/poc/genui_spike/genui_eval_bench 200

// GCC at -O3 inlines the replaced operator new/delete pair into std::make_unique and then flags the
// free() inside our operator delete; the pair is intentionally malloc/free (same suppression as
// the other allocation probes).
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

#include "genui_fixtures.hpp"
#include "genui_instance.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/detail/aligned_alloc.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

bool g_counting = false;
std::size_t g_allocations = 0;
std::size_t g_bytes = 0;

void count_alloc(std::size_t size) {
    if (g_counting) {
        ++g_allocations;
        g_bytes += size;
    }
}

} // namespace

void* operator new(std::size_t size) {
    count_alloc(size);
    if (void* p = std::malloc(size == 0 ? 1 : size)) {
        return p;
    }
    throw std::bad_alloc();
}
void* operator new(std::size_t size, std::align_val_t alignment) {
    count_alloc(size);
    return tessera::detail::aligned_allocate(size, alignment);
}
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    count_alloc(size);
    return std::malloc(size == 0 ? 1 : size);
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    count_alloc(size);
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
void operator delete(void* p, std::align_val_t) noexcept {
    tessera::detail::aligned_release(p);
}
void operator delete(void* p, std::size_t, std::align_val_t) noexcept {
    tessera::detail::aligned_release(p);
}

namespace {

using namespace tessera::genui_spike;
namespace eval = tessera::compiler::eval;

std::uint64_t now_ns() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
}

double median_us(std::vector<std::uint64_t> values) {
    if (values.empty()) {
        return 0.0;
    }
    std::ranges::sort(values);
    return static_cast<double>(values[values.size() / 2]) / 1000.0;
}

std::size_t lines_of(const std::string& text) {
    return static_cast<std::size_t>(std::ranges::count(text, '\n'));
}

struct Corpus {
    const char* name;
    const char* path;
};

constexpr Corpus kCorpus[] = {
    {"card", "card"},
    {"form", "form"},
    {"dashboard", "dashboard"},
    {"model_written", "model_written"},
    {"server_widget", "server_widget"},
};

struct HandlerRow {
    std::string id;
    std::size_t actions = 0;
    double median_us = 0.0;
    std::size_t steps = 0;
    std::size_t allocs = 0;
    std::size_t bytes = 0;
};

struct FixtureRow {
    std::string name;
    std::size_t lines = 0;
    std::size_t ir_nodes = 0;
    std::size_t scene_nodes = 0;
    double update_build_us = 0.0;
    double update_layout_us = 0.0;
    double update_total_us = 0.0;
    std::size_t update_allocs = 0;
    std::size_t update_bytes = 0;
    std::vector<HandlerRow> handlers;
};

eval::Evaluator::Budget contract_budget() {
    const SandboxLimits limits;
    eval::Evaluator::Budget budget;
    budget.max_value_bytes = limits.max_value_bytes;
    budget.max_steps = limits.max_handler_steps;
    budget.max_depth = limits.max_handler_depth;
    return budget;
}

// Runs one handler against a fresh copy of the instance scope; the copy is made outside the timed
// and counted window, so the row is the evaluator's own cost and allocations.
std::expected<void, eval::EvalError>
run_handler(eval::Evaluator& evaluator, const std::vector<tessera::compiler::ir::Action>& actions,
            const eval::Scope& base, bool measure_time, std::uint64_t& elapsed_ns,
            std::size_t& steps, std::size_t& allocs, std::size_t& bytes) {
    eval::Scope work = base;
    evaluator.reset_steps();
    if (measure_time) {
        const std::uint64_t started = now_ns();
        auto result = evaluator.run(actions, work);
        elapsed_ns = now_ns() - started;
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
    } else {
        g_allocations = 0;
        g_bytes = 0;
        g_counting = true;
        auto result = evaluator.run(actions, work);
        g_counting = false;
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        allocs = g_allocations;
        bytes = g_bytes;
    }
    steps = evaluator.steps();
    return {};
}

std::optional<FixtureRow> measure_fixture(const Corpus& corpus, int runs, std::string& failure) {
    const std::string source = fixture(corpus.path);
    if (source.empty()) {
        failure = std::string("fixture `") + corpus.path + "` is missing";
        return std::nullopt;
    }
    auto compiled = compile(source, repository_package(), CompileOptions{});
    if (!compiled) {
        failure = std::string(corpus.name) + ": " + compiled.error().code + ": " +
                  compiled.error().detail;
        return std::nullopt;
    }
    std::shared_ptr<const CompiledUnit> unit = std::move(*compiled);
    const std::shared_ptr<const HostStyle> style = HostStyle::create({}, 320.0f, 240.0f);

    FixtureRow row;
    row.name = corpus.name;
    row.lines = lines_of(source);
    row.ir_nodes = unit->ir_nodes;
    row.scene_nodes = 0;

    Instance::Options options;
    options.clock = now_ns;
    Instance instance(unit, style, options);
    if (auto failed = instance.build()) {
        failure = std::string(corpus.name) + ": " + failed->code + ": " + failed->detail;
        return std::nullopt;
    }
    row.scene_nodes = instance.node_count();

    // One extra uncounted warm-up, so lazily created process-wide state is not charged to row 1.
    if (auto failed = instance.build()) {
        failure = std::string(corpus.name) + ": " + failed->code + ": " + failed->detail;
        return std::nullopt;
    }

    // Update: Instance::build() with its injected clock; build_ns covers evaluator + scene build,
    // layout_ns covers style/layout/settle.
    std::vector<std::uint64_t> build_samples;
    std::vector<std::uint64_t> layout_samples;
    std::vector<std::uint64_t> total_samples;
    build_samples.reserve(static_cast<std::size_t>(runs));
    layout_samples.reserve(static_cast<std::size_t>(runs));
    total_samples.reserve(static_cast<std::size_t>(runs));
    for (int run = 0; run < runs; ++run) {
        if (auto failed = instance.build()) {
            failure =
                std::string(corpus.name) + ": rebuild " + failed->code + ": " + failed->detail;
            return std::nullopt;
        }
        const StageTimes& times = instance.times();
        build_samples.push_back(times.build_ns);
        layout_samples.push_back(times.layout_ns);
        total_samples.push_back(times.build_ns + times.layout_ns);
    }
    row.update_build_us = median_us(std::move(build_samples));
    row.update_layout_us = median_us(std::move(layout_samples));
    row.update_total_us = median_us(std::move(total_samples));

    // Allocation per update: one build after warm-up, counted exactly.
    g_allocations = 0;
    g_bytes = 0;
    g_counting = true;
    auto rebuilt = instance.build();
    g_counting = false;
    if (rebuilt) {
        failure = std::string(corpus.name) + ": counted rebuild failed: " + rebuilt->code + ": " +
                  rebuilt->detail;
        return std::nullopt;
    }
    row.update_allocs = g_allocations;
    row.update_bytes = g_bytes;

    // Handlers: every inline handler of the selected component that takes no parameter and reads
    // no list-template capture; each runs against the built scope with the contract budget.
    const auto& component = unit->selected();
    const eval::Scope base_scope = instance.scope();
    eval::Evaluator evaluator;
    evaluator.set_record_types(&unit->module.types);
    evaluator.set_budget(contract_budget());
    for (const auto& handler : component.handlers) {
        if (!handler.params.empty() || !handler.captures.empty() || handler.async ||
            handler.actions.empty()) {
            continue;
        }
        std::uint64_t warm_ns = 0;
        std::size_t warm_steps = 0;
        std::size_t warm_allocs = 0;
        std::size_t warm_bytes = 0;
        auto warm = run_handler(evaluator, handler.actions, base_scope, true, warm_ns, warm_steps,
                                warm_allocs, warm_bytes);
        if (!warm) {
            continue; // a handler needing an event payload cannot run against the built scope
        }
        HandlerRow handler_row;
        handler_row.id = handler.id;
        handler_row.actions = handler.actions.size();
        std::vector<std::uint64_t> samples;
        samples.reserve(static_cast<std::size_t>(runs));
        for (int run = 0; run < runs; ++run) {
            std::uint64_t elapsed = 0;
            std::size_t steps = 0;
            std::size_t allocs = 0;
            std::size_t bytes = 0;
            if (!run_handler(evaluator, handler.actions, base_scope, true, elapsed, steps, allocs,
                             bytes)) {
                break;
            }
            samples.push_back(elapsed);
        }
        if (static_cast<int>(samples.size()) != runs) {
            continue;
        }
        handler_row.median_us = median_us(std::move(samples));
        std::uint64_t counted_ns = 0;
        if (!run_handler(evaluator, handler.actions, base_scope, false, counted_ns,
                         handler_row.steps, handler_row.allocs, handler_row.bytes)) {
            continue;
        }
        row.handlers.push_back(std::move(handler_row));
    }
    return row;
}

} // namespace

int main(int argc, char** argv) {
    const int runs = argc > 1 && std::atoi(argv[1]) > 0 ? std::atoi(argv[1]) : 200;
    constexpr double kFrameBudget120HzUs = 1000.0 * 1000.0 / 120.0;
    std::printf("build: %s\n", [&] {
#if defined(NDEBUG)
        return "Release";
#else
        return "Debug (timings not representative; use the Release preset)";
#endif
    }());
    std::printf("runs: %d (median microseconds; allocation counts are exact per build/run)\n",
                runs);
    std::printf("120 Hz frame budget: %.2f us\n\n", kFrameBudget120HzUs);

    std::vector<FixtureRow> rows;
    for (const Corpus& corpus : kCorpus) {
        std::string failure;
        auto measured = measure_fixture(corpus, runs, failure);
        if (!measured) {
            std::printf("%s\n", failure.c_str());
            return 1;
        }
        rows.push_back(std::move(*measured));
    }

    std::printf("%-14s %5s %5s %7s %11s %12s %10s %9s %10s %8s %11s %7s %12s %12s %10s %8s\n",
                "source", "lines", "nodes", "irNodes", "updateBuild", "updateLayout", "updateTotal",
                "updAllocs", "updBytes", "handlers", "worstHandler", "hSteps", "hAllocs", "hBytes",
                "frameUs", "frame%");
    bool over_budget = false;
    double worst_frame_us = 0.0;
    std::string worst_source;
    for (const FixtureRow& row : rows) {
        // The representative handler is the one that does the most evaluator work (steps, then
        // actions, then id), so the row is reproducible across timing noise. Its median time is
        // the per-handler cost added to the update for the frame figure.
        const HandlerRow* worst = nullptr;
        for (const HandlerRow& handler : row.handlers) {
            if (worst == nullptr || handler.steps > worst->steps ||
                (handler.steps == worst->steps && handler.actions > worst->actions) ||
                (handler.steps == worst->steps && handler.actions == worst->actions &&
                 handler.id < worst->id)) {
                worst = &handler;
            }
        }
        const double handler_us = worst != nullptr ? worst->median_us : 0.0;
        const double frame_us = row.update_total_us + handler_us;
        const double frame_pct = frame_us / kFrameBudget120HzUs * 100.0;
        if (frame_us > kFrameBudget120HzUs) {
            over_budget = true;
        }
        if (frame_us > worst_frame_us) {
            worst_frame_us = frame_us;
            worst_source = row.name;
        }
        std::printf("%-14s %5zu %5zu %7zu %11.2f %12.2f %10.2f %9zu %10zu %8zu %11s %7zu %12zu "
                    "%12zu %10.2f %7.2f\n",
                    row.name.c_str(), row.lines, row.scene_nodes, row.ir_nodes, row.update_build_us,
                    row.update_layout_us, row.update_total_us, row.update_allocs, row.update_bytes,
                    row.handlers.size(), worst != nullptr ? worst->id.c_str() : "-",
                    worst != nullptr ? worst->steps : 0, worst != nullptr ? worst->allocs : 0,
                    worst != nullptr ? worst->bytes : 0, frame_us, frame_pct);
    }
    std::printf("\nthreshold: 120 Hz frame = %.2f us; worst unit (%s) = %.2f us (%.2f%% of frame); "
                "vm_required=%s\n",
                kFrameBudget120HzUs, worst_source.c_str(), worst_frame_us,
                worst_frame_us / kFrameBudget120HzUs * 100.0, over_budget ? "yes" : "no");
    return 0;
}

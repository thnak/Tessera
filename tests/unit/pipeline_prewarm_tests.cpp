// SPDX-License-Identifier: MIT
//
// Pipeline pre-warm scheduling (ADR-145 decision 4, issue #1860): builds start only after the
// first frame, run one at a time on the background lane, never block the UI thread, report failures
// per build without stalling the queue, and add no allocation to an idle frame.
//
// The allocation window uses the repo's replaced-global-`operator new` technique (the same one
// `chart_node_allocation` and `alloc_per_frame_tests` use): every allocation in this binary is
// counted, so a measured zero is exact. Only the idle `collect()` is measured; posting a build is
// a finite startup cost and is allowed to allocate.

// GCC at -O3 inlines the replaced operator new/delete pair into std::make_unique and flags the
// free() inside our operator delete; the pair is intentionally malloc/free.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

#include "tessera/appfw/pipeline_prewarm.hpp"
#include "tessera/detail/aligned_alloc.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <cstdlib>
#include <memory>
#include <new>
#include <stdexcept>
#include <string_view>

namespace {

std::size_t g_allocations = 0;

void count_allocation() noexcept {
    ++g_allocations;
}

int failures = 0;

bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "pipeline_prewarm: " << message << "\n";
        ++failures;
    }
    return condition;
}

} // namespace

void* operator new(std::size_t size) {
    count_allocation();
    if (void* const memory = std::malloc(size == 0 ? 1 : size)) {
        return memory;
    }
    throw std::bad_alloc();
}

void* operator new(std::size_t size, std::align_val_t alignment) {
    count_allocation();
    return tessera::detail::aligned_allocate(size, alignment);
}

void operator delete(void* pointer, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}

void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}

void* operator new[](std::size_t size) {
    return ::operator new(size);
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    try {
        return ::operator new(size);
    } catch (...) {
        return nullptr;
    }
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    try {
        return ::operator new(size);
    } catch (...) {
        return nullptr;
    }
}

void operator delete(void* memory) noexcept {
    std::free(memory);
}

void operator delete[](void* memory) noexcept {
    std::free(memory);
}

void operator delete(void* memory, std::size_t) noexcept {
    std::free(memory);
}

void operator delete[](void* memory, std::size_t) noexcept {
    std::free(memory);
}

namespace {

namespace rhi = tessera::rendering::rhi;
using tessera::appfw::PipelinePrewarm;
using tessera::runtime::IoLane;
using tessera::runtime::IoTask;
using tessera::runtime::ManualIoExecutor;

std::unique_ptr<rhi::Pipeline> build_pipeline(rhi::Device& device) {
    return device.create_pipeline(rhi::PipelineDesc{});
}

} // namespace

int main() {
    auto device = tessera::rendering::null::create_null_device({});
    ManualIoExecutor executor;

    {
        // Builds queue but do nothing until the first frame presented.
        PipelinePrewarm prewarm(executor);
        const auto first = prewarm.add([&] { return build_pipeline(*device); });
        const auto second = prewarm.add([&] { return build_pipeline(*device); });
        const auto third = prewarm.add([&] { return build_pipeline(*device); });
        expect(first.has_value() && second.has_value() && third.has_value(),
               "three builds are accepted");
        expect(first != second && second != third, "every build has a stable, distinct token");
        expect(prewarm.pending() == 3, "all three are pending before the first frame");
        expect(executor.pending_work() == 0, "nothing is posted before the first frame");
        PipelinePrewarm::Built idle[4];
        expect(prewarm.collect(idle) == 0, "collect before start returns nothing");

        expect(prewarm.start_after_first_frame(), "the first frame starts prewarming");
        expect(!prewarm.start_after_first_frame(), "starting twice is a no-op");
        expect(executor.pending_work(IoLane::Background) == 1,
               "exactly one build is in flight, on the background lane");
        expect(prewarm.busy(), "a posted build counts as busy");
        expect(executor.pending_work(IoLane::Interactive) == 0,
               "pre-warm never uses the interactive lane");

        // Run the body; the scheduler posts the next build only when the UI thread collects.
        (void)executor.run(1);
        expect(executor.pending_work(IoLane::Background) == 0, "the first body ran");
        expect(!prewarm.busy(), "a finished body is no longer busy");
        expect(prewarm.completed() == 0, "counters update on the UI-thread collect");
        PipelinePrewarm::Built results[4];
        expect(prewarm.collect(results) == 1, "the first result is collected");
        expect(results[0].token == *first && results[0].pipeline != nullptr && !results[0].failed,
               "the first result is the first build's pipeline");
        expect(prewarm.pending() == 2, "two builds remain pending");
        expect(executor.pending_work(IoLane::Background) == 1, "collect posts the next build");

        (void)executor.run(1);
        expect(prewarm.collect(results) == 1 && results[0].token == *second,
               "the second result is collected in order");
        (void)executor.run(1);
        expect(prewarm.collect(results) == 1 && results[0].token == *third,
               "the third result is collected in order");
        expect(prewarm.pending() == 0 && prewarm.completed() == 3, "the queue drained");
        expect(!prewarm.start_after_first_frame(), "nothing is left to start");

        // A steady-state frame: nothing ready, so collect allocates nothing.
        const std::size_t before = g_allocations;
        for (int frame = 0; frame < 8; ++frame) {
            (void)prewarm.collect(results);
        }
        expect(g_allocations == before, "an idle collect adds no allocation");
    }

    {
        // A failing build is counted, releases its slot, and never stalls the queue.
        PipelinePrewarm prewarm(executor);
        const auto ok = prewarm.add([&] { return build_pipeline(*device); });
        const auto throws = prewarm.add([]() -> std::unique_ptr<rhi::Pipeline> {
            throw std::runtime_error("no optional pipeline");
        });
        const auto skipped = prewarm.add([] { return std::unique_ptr<rhi::Pipeline>{}; });
        expect(ok && throws && skipped, "mixed builds are accepted");
        (void)prewarm.start_after_first_frame();
        PipelinePrewarm::Built results[4];
        for (int build = 0; build < 3; ++build) {
            (void)executor.run(1);
            (void)prewarm.collect(results);
        }
        expect(prewarm.failed() == 1, "the throwing build is counted as failed");
        expect(prewarm.skipped() == 1, "a null build is counted as skipped");
        expect(prewarm.completed() == 1, "the supported build still completed");
        expect(prewarm.pending() == 0, "failures do not leave the queue stuck");
    }

    {
        // A refused post is retried, not dropped and not busy-looped.
        ManualIoExecutor tiny(1, 1);
        expect(tiny.post(IoTask{[] {}, {}, IoLane::Background}), "the lane is filled");
        PipelinePrewarm prewarm(tiny);
        const auto token = prewarm.add([&] { return build_pipeline(*device); });
        expect(token.has_value(), "the build is accepted");
        (void)prewarm.start_after_first_frame();
        expect(prewarm.refused() == 1, "the refused post is counted");
        expect(prewarm.pending() == 1, "the build is still pending");
        (void)tiny.run(1);
        PipelinePrewarm::Built results[2];
        expect(prewarm.collect(results) == 0, "collect retries the post");
        expect(tiny.pending_work(IoLane::Background) == 1, "the retry posted the build");
        (void)tiny.run(1);
        expect(prewarm.collect(results) == 1 && results[0].pipeline != nullptr,
               "the retried build completes");
        expect(prewarm.refused() == 1, "a successful retry does not add refusals");
    }

    {
        // Capacity is a hard bound, not a growth point.
        PipelinePrewarm prewarm(executor, 1);
        expect(prewarm.add([] { return std::unique_ptr<rhi::Pipeline>{}; }).has_value(),
               "the single slot accepts a build");
        expect(!prewarm.add([] { return std::unique_ptr<rhi::Pipeline>{}; }).has_value(),
               "a full scheduler refuses instead of growing");
    }

    {
        // Teardown: cancel drops queued work and discards in-flight results.
        PipelinePrewarm prewarm(executor);
        (void)prewarm.add([&] { return build_pipeline(*device); });
        (void)prewarm.add([&] { return build_pipeline(*device); });
        (void)prewarm.start_after_first_frame();
        expect(executor.pending_work(IoLane::Background) == 1, "one build is in flight");
        prewarm.cancel();
        expect(prewarm.pending() == 0, "cancel leaves nothing pending");
        expect(prewarm.busy(), "an in-flight body is still busy after cancel");
        (void)executor.run(1);
        expect(!prewarm.busy(), "the cancelled body finished");
        PipelinePrewarm::Built results[2];
        expect(prewarm.collect(results) == 0, "a result after cancel is discarded");
        expect(executor.pending_work(IoLane::Background) == 0,
               "the cancelled queue posts no further build");
    }

    {
        // The built callback alone drives the whole queue, so a static scene needs no present.
        std::size_t installed = 0;
        int calls = 0;
        {
            PipelinePrewarm prewarm(executor);
            prewarm.set_on_built([&] {
                PipelinePrewarm::Built results[4];
                ++calls;
                installed += prewarm.collect(results);
            });
            (void)prewarm.add([&] { return build_pipeline(*device); });
            (void)prewarm.add([&] { return build_pipeline(*device); });
            (void)prewarm.start_after_first_frame();
            for (int round = 0; round < 4; ++round) {
                (void)executor.run(1);
                (void)executor.run_completions(4);
            }
            expect(calls == 2 && installed == 2 && prewarm.pending() == 0,
                   "each finished build is collected and starts the next one");
        }
        {
            PipelinePrewarm prewarm(executor);
            prewarm.set_on_built([&] { ++calls; });
            (void)prewarm.add([&] { return build_pipeline(*device); });
            (void)prewarm.start_after_first_frame();
            (void)executor.run(1);
        }
        (void)executor.run_completions(4);
        expect(calls == 2, "a destroyed scheduler's callback never runs");
    }

    if (failures != 0) {
        tessera::testing::err() << "pipeline_prewarm: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "pipeline_prewarm: ok\n";
    return 0;
}

// SPDX-License-Identifier: MIT
//
// Prefetch on reactivation (#1859, ADR-147 decision 4): the bounded single-flight prefetcher posts
// its ranges to the background I/O lane and never runs them inline; a repeated reactivation edge is
// coalesced; the executor's bound and the registration bounds reject instead of growing; the
// platform arm rounds inward; and teardown cancels queued work without touching a destroyed
// prefetcher. Driven entirely by `ManualIoExecutor` and an injected prefetch function: no thread,
// no wall clock, no real disk.

#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/runtime/page_prefetch.hpp"
#include "tessera/runtime/reactivation_prefetch.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#elif defined(__unix__) || defined(__APPLE__)
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace {

using tessera::runtime::IoLane;
using tessera::runtime::ManualIoExecutor;
using tessera::runtime::ReactivationPrefetcher;

int g_failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "reactivation_prefetch: " << message << "\n";
        ++g_failures;
    }
}

// One recorded call of the injected platform arm. `fail_on` makes that call answer false, the way
// a platform may refuse a range (Emscripten, an unbacked mapping).
struct FakePrefetch {
    std::vector<std::size_t> calls;
    std::size_t fail_on = static_cast<std::size_t>(-1);

    bool operator()(std::span<const std::byte> range) {
        const std::size_t index = calls.size();
        calls.push_back(range.size());
        return index != fail_on;
    }
};

std::size_t page_size() noexcept {
#if defined(_WIN32)
    SYSTEM_INFO info{};
    ::GetSystemInfo(&info);
    return static_cast<std::size_t>(info.dwPageSize);
#elif defined(__unix__) || defined(__APPLE__)
    const long size = ::sysconf(_SC_PAGESIZE);
    return size > 0 ? static_cast<std::size_t>(size) : 0;
#else
    return 0;
#endif
}

} // namespace

int main() {
    // A request with nothing registered posts nothing and is counted as empty.
    {
        ManualIoExecutor executor{4, 4};
        FakePrefetch prefetch;
        ReactivationPrefetcher fetcher(executor, {},
                                       [&prefetch](auto range) { return prefetch(range); });
        expect(!fetcher.request(), "empty request refused");
        expect(fetcher.stats().empty == 1, "empty request counted");
        expect(executor.pending_work() == 0, "empty request posted nothing");
        expect(fetcher.stats().requests == 0, "empty request tried no post");
    }

    // A request posts one background job and runs nothing on the calling thread; the completion
    // applies the worker's counts.
    {
        ManualIoExecutor executor{4, 4};
        FakePrefetch prefetch;
        ReactivationPrefetcher fetcher(executor, {},
                                       [&prefetch](auto range) { return prefetch(range); });
        std::vector<std::byte> first(4096);
        std::vector<std::byte> second(8192);
        expect(fetcher.add_range(first), "first range registered");
        expect(fetcher.add_range(second), "second range registered");
        expect(fetcher.stats().ranges == 2, "two ranges live");

        expect(fetcher.request(), "request posted");
        expect(prefetch.calls.empty(), "no prefetch ran inline");
        expect(executor.pending_work(IoLane::Background) == 1, "posted on the background lane");
        expect(fetcher.stats().pending, "pending while queued");

        expect(executor.run_one(), "background body ran");
        expect(prefetch.calls.size() == 2, "both ranges prefetched");
        expect(prefetch.calls[0] == 4096 && prefetch.calls[1] == 8192, "exact range sizes");
        expect(fetcher.stats().pending, "still pending until the completion");

        expect(executor.run_completions(4) == 1, "completion drained");
        const auto stats = fetcher.stats();
        expect(!stats.pending, "not pending after the completion");
        expect(stats.completed == 1, "one job completed");
        expect(stats.prefetched == 2, "two ranges advised");
        expect(stats.bytes == 4096 + 8192, "bytes summed");
        expect(stats.failed == 0, "nothing failed");
    }

    // A second reactivation edge while one job is in flight is coalesced, not queued.
    {
        ManualIoExecutor executor{4, 4};
        FakePrefetch prefetch;
        ReactivationPrefetcher fetcher(executor, {},
                                       [&prefetch](auto range) { return prefetch(range); });
        std::vector<std::byte> range(4096);
        expect(fetcher.add_range(range), "range registered");
        expect(fetcher.request(), "first request posted");
        expect(!fetcher.request(), "second request coalesced");
        expect(fetcher.stats().coalesced == 1, "coalesced request counted");
        expect(executor.pending_work(IoLane::Background) == 1, "one job queued");
        executor.run_one();
        executor.run_completions(4);
        expect(prefetch.calls.size() == 1, "one prefetch pass");

        // Once the job has landed a new edge posts again.
        expect(fetcher.request(), "request after completion posts");
        expect(executor.run_one(), "second body ran");
        executor.run_completions(4);
        expect(prefetch.calls.size() == 2, "second prefetch pass");
    }

    // The executor's own bound refuses the post (the fake lane is full); a later edge retries.
    {
        ManualIoExecutor executor{4, 1};
        FakePrefetch prefetch;
        ReactivationPrefetcher fetcher(executor, {},
                                       [&prefetch](auto range) { return prefetch(range); });
        std::vector<std::byte> range(4096);
        expect(fetcher.add_range(range), "range registered");

        tessera::runtime::IoTask blocker;
        blocker.lane = IoLane::Background;
        blocker.work = [] {};
        expect(executor.post(std::move(blocker)), "background lane filled");

        expect(!fetcher.request(), "request refused at the executor bound");
        expect(fetcher.stats().rejected == 1, "refusal counted");
        expect(!fetcher.stats().pending, "refused request is not pending");

        expect(executor.run_one(), "blocker ran");
        executor.run_completions(4);
        expect(fetcher.request(), "retry after the slot frees posts");
        executor.run_one();
        executor.run_completions(4);
        expect(prefetch.calls.size() == 1, "retry prefetched once");
    }

    // Registration bounds: range count, total bytes and duplicates are refused, not truncated.
    {
        ManualIoExecutor executor{4, 4};
        FakePrefetch prefetch;
        ReactivationPrefetcher::Config config;
        config.max_ranges = 2;
        config.max_total_bytes = 4096;
        ReactivationPrefetcher fetcher(executor, config,
                                       [&prefetch](auto range) { return prefetch(range); });
        std::vector<std::byte> first(2048);
        std::vector<std::byte> second(2048);
        std::vector<std::byte> third(2048);
        expect(fetcher.add_range(first), "first registered");
        expect(fetcher.add_range(second), "second registered");
        expect(!fetcher.add_range(first), "duplicate refused");
        expect(!fetcher.add_range(third), "range past the count bound refused");
        expect(fetcher.stats().ranges == 2, "two ranges live");
        expect(fetcher.stats().rejected == 2, "both refusals counted");
    }
    {
        ManualIoExecutor executor{4, 4};
        FakePrefetch prefetch;
        ReactivationPrefetcher::Config config;
        config.max_total_bytes = 4096;
        ReactivationPrefetcher fetcher(executor, config,
                                       [&prefetch](auto range) { return prefetch(range); });
        std::vector<std::byte> small(2048);
        std::vector<std::byte> large(4096);
        expect(fetcher.add_range(small), "small range registered");
        expect(!fetcher.add_range(large), "range past the byte bound refused");
        expect(fetcher.stats().rejected == 1, "byte-bound refusal counted");
    }

    // A refused range is counted and the pass still warms the rest.
    {
        ManualIoExecutor executor{4, 4};
        FakePrefetch prefetch;
        prefetch.fail_on = 0;
        ReactivationPrefetcher fetcher(executor, {},
                                       [&prefetch](auto range) { return prefetch(range); });
        std::vector<std::byte> first(4096);
        std::vector<std::byte> second(8192);
        expect(fetcher.add_range(first) && fetcher.add_range(second), "ranges registered");
        expect(fetcher.request(), "request posted");
        executor.run_one();
        executor.run_completions(4);
        const auto stats = fetcher.stats();
        expect(prefetch.calls.size() == 2, "both ranges attempted");
        expect(stats.failed == 1, "refused range counted");
        expect(stats.prefetched == 1, "other range advised");
        expect(stats.bytes == 8192, "only the advised range's bytes count");
    }

    // Cancellation stops a queued job between ranges before it touches memory.
    {
        ManualIoExecutor executor{4, 4};
        FakePrefetch prefetch;
        auto fetcher = std::make_unique<ReactivationPrefetcher>(
            executor, ReactivationPrefetcher::Config{},
            [&prefetch](auto range) { return prefetch(range); });
        std::vector<std::byte> range(4096);
        expect(fetcher->add_range(range), "range registered");
        expect(fetcher->request(), "request posted");
        fetcher->cancel();
        expect(!fetcher->request(), "request after cancel refused");
        executor.run_one();
        executor.run_completions(4);
        expect(prefetch.calls.empty(), "cancelled job prefetched nothing");
    }

    // Destruction with a job still queued: the body sees the cancelled token and the completion
    // finds no state, so nothing touches the destroyed prefetcher and no memory is advised.
    {
        ManualIoExecutor executor{4, 4};
        FakePrefetch prefetch;
        {
            ReactivationPrefetcher fetcher(executor, {},
                                           [&prefetch](auto range) { return prefetch(range); });
            std::vector<std::byte> range(4096);
            expect(fetcher.add_range(range), "range registered");
            expect(fetcher.request(), "request posted");
        }
        expect(executor.run_one(), "queued body still runs");
        expect(executor.run_completions(4) == 1, "queued completion still runs");
        expect(prefetch.calls.empty(), "destroyed prefetcher advised nothing");
    }

    // The platform arm: empty is refused; a page-aligned range inside a live allocation is
    // advised on a platform with the hint and reported unavailable elsewhere. The call is
    // best-effort, so the assertion is "contained pages succeed where supported".
    {
        expect(!tessera::runtime::prefetch_pages({}), "empty range refused");
        const std::size_t page = page_size();
#if defined(_WIN32) || defined(__unix__) || defined(__APPLE__)
        if (page != 0) {
            // Four pages of slack let the test find two page-aligned pages inside the vector
            // without depending on the allocator's alignment.
            std::vector<std::byte> buffer(page * 6);
            const auto address = reinterpret_cast<std::uintptr_t>(buffer.data());
            const std::uintptr_t aligned =
                (address + page - 1) & ~(static_cast<std::uintptr_t>(page) - 1);
            if (aligned + page * 2 <= address + buffer.size()) {
                const auto* start = reinterpret_cast<const std::byte*>(aligned);
                expect(tessera::runtime::prefetch_pages({start, page * 2}),
                       "two contained pages advised");
                expect(!tessera::runtime::prefetch_pages({start, page - 1}),
                       "sub-page range refused");
            }
        }
#else
        std::vector<std::byte> buffer(8192);
        expect(!tessera::runtime::prefetch_pages({buffer.data(), buffer.size()}),
               "unsupported platform reports false");
#endif
    }

    if (g_failures != 0) {
        tessera::testing::err() << "reactivation_prefetch: " << g_failures << " failure(s)\n";
        return 1;
    }
    return 0;
}

// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <optional>

namespace tessera::runtime {

// What the allocator reports about the heap, in bytes. `cached` is memory the allocator holds from
// the OS but is not using (freed blocks it kept), which is what a trim can give back.
struct HeapSample {
    std::size_t in_use = 0;
    std::size_t cached = 0;
};

struct HeapTrimConfig {
    // The cached memory must be at least this much AND this share of the heap before a trim is
    // worth its cost (a trim walks the free lists and unmaps pages the next burst has to fault back
    // in).
    std::size_t min_cached_bytes = 32U * 1024U * 1024U;
    double min_cached_fraction = 0.25;
    // The heap must have been quiet this long: no frame produced and no growth beyond
    // `growth_bytes` between two samples. A scene that is still being built or scrolled is about to
    // reuse the memory.
    double quiet_seconds = 2.0;
    std::size_t growth_bytes = 4U * 1024U * 1024U;
    // Samples are not taken more often than this (reading the allocator is not free).
    double sample_interval_seconds = 1.0;
    // Between trims: the first wait, doubled after every trim that gave back less than
    // `useful_bytes` (the heap refills as fast as it is trimmed) up to the maximum, and reset after
    // a trim that was worth it.
    double min_interval_seconds = 30.0;
    double max_interval_seconds = 600.0;
    std::size_t useful_bytes = 16U * 1024U * 1024U;
};

// When to hand freed heap pages back to the OS (docs/design/perf-adr-085-089-baseline.md, "Where
// the memory is"). Pure decision logic over samples and a clock the caller supplies, so it is
// deterministic to test; `heap_sample` and `heap_trim` are the allocator seam.
//
// Trimming is a policy, not a reflex: only from a settled scene, only when a large share of the
// heap is cached, never right after growth, and with a backoff that doubles while trims keep
// reclaiming little, so a workload that rebuilds its heap does not pay for a trim and a page-fault
// storm in turn.
class HeapTrimPolicy {
public:
    explicit HeapTrimPolicy(HeapTrimConfig config = {})
        : config_(config) {}

    // A frame was produced: the scene is not settled.
    void note_busy(double now) noexcept {
        quiet_since_ = now;
        sampled_ = false;
    }

    // Whether the caller should read the allocator now (it is quiet, and sampling is due).
    [[nodiscard]] bool should_sample(double now) const noexcept;

    // Decides on a sample taken at `now`. True: trim, then report `trimmed`.
    [[nodiscard]] bool should_trim(const HeapSample& sample, double now) noexcept;

    // The result of a trim: how many bytes of cached memory it returned.
    void trimmed(std::size_t reclaimed, double now) noexcept;

    [[nodiscard]] double current_interval() const noexcept {
        return interval_;
    }

private:
    HeapTrimConfig config_;
    double quiet_since_ = 0.0;
    double last_sample_ = -1.0e18;
    double next_allowed_ = 0.0;
    double interval_ = 0.0;
    std::size_t last_in_use_ = 0;
    bool sampled_ = false;
};

// The allocator's own numbers, or nullopt where this platform has none wired (only glibc today).
[[nodiscard]] std::optional<HeapSample> heap_sample() noexcept;
// Asks the allocator to return its cached pages and reports how many bytes of resident memory that
// freed (the resident-set drop: the allocator's own free counters keep counting pages it has
// already returned, so they cannot say). Zero where unsupported.
std::size_t heap_trim() noexcept;

} // namespace tessera::runtime

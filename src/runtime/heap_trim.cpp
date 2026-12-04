// SPDX-License-Identifier: MIT

#include "tessera/runtime/heap_trim.hpp"

#include <algorithm>

#if defined(__GLIBC__)
#include <cstdio>
#include <malloc.h>
#include <unistd.h>
#endif

namespace tessera::runtime {

bool HeapTrimPolicy::should_sample(double now) const noexcept {
    return now >= next_allowed_ && now - quiet_since_ >= config_.quiet_seconds &&
           now - last_sample_ >= config_.sample_interval_seconds;
}

bool HeapTrimPolicy::should_trim(const HeapSample& sample, double now) noexcept {
    last_sample_ = now;
    if (interval_ == 0.0) {
        interval_ = config_.min_interval_seconds;
    }
    // Growth since the last sample means something is still allocating: wait for it to stop.
    const bool grew = sampled_ && sample.in_use > last_in_use_ &&
                      sample.in_use - last_in_use_ > config_.growth_bytes;
    last_in_use_ = sample.in_use;
    sampled_ = true;
    if (grew) {
        quiet_since_ = now;
        return false;
    }
    if (now - quiet_since_ < config_.quiet_seconds || now < next_allowed_) {
        return false;
    }
    const std::size_t heap = sample.in_use + sample.cached;
    const double share =
        heap > 0 ? static_cast<double>(sample.cached) / static_cast<double>(heap) : 0.0;
    return sample.cached >= config_.min_cached_bytes && share >= config_.min_cached_fraction;
}

void HeapTrimPolicy::trimmed(std::size_t reclaimed, double now) noexcept {
    if (reclaimed >= config_.useful_bytes) {
        interval_ = config_.min_interval_seconds;
    } else {
        interval_ = std::min(std::max(interval_, config_.min_interval_seconds) * 2.0,
                             config_.max_interval_seconds);
    }
    next_allowed_ = now + interval_;
}

std::optional<HeapSample> heap_sample() noexcept {
#if defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 33))
    const struct mallinfo2 info = mallinfo2();
    HeapSample sample;
    // `uordblks` + `hblkhd` is memory handed to the program (arena and mmapped blocks); `fordblks`
    // is the free space the arenas keep. Mmapped blocks go back at free, so only the arenas cache.
    sample.in_use = static_cast<std::size_t>(info.uordblks) + static_cast<std::size_t>(info.hblkhd);
    sample.cached = static_cast<std::size_t>(info.fordblks);
    return sample;
#else
    return std::nullopt;
#endif
}

namespace {

#if defined(__GLIBC__)
// Resident set in bytes from /proc/self/statm; zero when unreadable.
std::size_t resident_bytes() noexcept {
    std::FILE* statm = std::fopen("/proc/self/statm", "r");
    if (statm == nullptr) {
        return 0;
    }
    unsigned long size = 0;
    unsigned long resident = 0;
    const int read = std::fscanf(statm, "%lu %lu", &size, &resident);
    std::fclose(statm);
    return read == 2 ? static_cast<std::size_t>(resident) *
                           static_cast<std::size_t>(sysconf(_SC_PAGESIZE))
                     : 0;
}
#endif

} // namespace

std::size_t heap_trim() noexcept {
#if defined(__GLIBC__)
    const std::size_t before = resident_bytes();
    (void)malloc_trim(0);
    const std::size_t after = resident_bytes();
    return before > after ? before - after : 0;
#else
    return 0;
#endif
}

} // namespace tessera::runtime

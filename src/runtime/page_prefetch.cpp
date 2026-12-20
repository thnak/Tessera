// SPDX-License-Identifier: MIT

#include "tessera/runtime/page_prefetch.hpp"

#include <cstdint>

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

namespace tessera::runtime {
namespace {

// The system page size, or 0 where this platform has no prefetch arm. Kept out of the alignment
// below so the two arms share one inward-rounding rule.
[[nodiscard]] std::uintptr_t page_size() noexcept {
#if defined(_WIN32)
    SYSTEM_INFO info{};
    ::GetSystemInfo(&info);
    return static_cast<std::uintptr_t>(info.dwPageSize);
#elif defined(__unix__) || defined(__APPLE__)
    const long size = ::sysconf(_SC_PAGESIZE);
    return size > 0 ? static_cast<std::uintptr_t>(size) : 0;
#else
    return 0;
#endif
}

} // namespace

bool prefetch_pages(std::span<const std::byte> range) noexcept {
    if (range.empty()) {
        return false;
    }
    const std::uintptr_t begin = reinterpret_cast<std::uintptr_t>(range.data());
    // `range.size()` is bounded by the address space, but the sum can still wrap; wrap it refused
    // rather than handed to the kernel as a small range at a wrong address.
    if (range.size() > UINTPTR_MAX - begin) {
        return false;
    }
    const std::uintptr_t end = begin + range.size();
    const std::uintptr_t page = page_size();
    if (page == 0 || begin > UINTPTR_MAX - (page - 1)) {
        return false;
    }
    // Round inward: advise only the pages entirely inside the caller's range.
    const std::uintptr_t aligned_begin = (begin + page - 1) & ~(page - 1);
    const std::uintptr_t aligned_end = end & ~(page - 1);
    if (aligned_end <= aligned_begin) {
        return false;
    }
    const auto bytes = static_cast<std::size_t>(aligned_end - aligned_begin);
#if defined(_WIN32)
    WIN32_MEMORY_RANGE_ENTRY entry{reinterpret_cast<void*>(aligned_begin), bytes};
    return ::PrefetchVirtualMemory(::GetCurrentProcess(), 1, &entry, 0) != FALSE;
#elif defined(__unix__) || defined(__APPLE__)
    return ::madvise(reinterpret_cast<void*>(aligned_begin), bytes, MADV_WILLNEED) == 0;
#else
    return false;
#endif
}

} // namespace tessera::runtime

// SPDX-License-Identifier: MIT
//
// Portable over-aligned raw allocation, for code that replaces the global `operator new` family.
//
// Why this exists: `ui::Node` allocates its objects on a cache-line boundary through the aligned
// form of `operator new` (node.hpp). A program that counts allocations by replacing only
// `operator new(std::size_t)` does not see those, because the default aligned form calls the system
// aligned allocator directly. The allocation-budget tests therefore replace the aligned forms as
// well, and use these two functions so the replacement is one line per form and identical on every
// toolchain (`std::aligned_alloc` is not available on MSVC).

#pragma once

#include <cstddef>
#include <cstdlib>
#include <new>

#if defined(_MSC_VER)
#include <malloc.h>
#elif defined(__ANDROID__)
// bionic gained `std::aligned_alloc` at API 28; the Android lane builds for API 24.
#include <android/api-level.h>
#endif

namespace tessera::detail {

// Throws `std::bad_alloc` on failure, like the global operator it backs. `size` is rounded up to a
// multiple of `alignment`, which `std::aligned_alloc` (and `_aligned_malloc`) require.
//
// Three allocator paths, because three toolchains disagree on `std::aligned_alloc`:
// - MSVC has no `std::aligned_alloc` at all and uses `_aligned_malloc` (freed with
// `_aligned_free`).
// - Android before API 28 has no `std::aligned_alloc` (bionic added it in API 28, and the lane
//   targets API 24), so it uses `posix_memalign`, which is in bionic from API 16.
// - Everywhere else (libstdc++, libc++ on Apple) uses `std::aligned_alloc`.
// `posix_memalign` differs from the others in three ways handled here: it takes a power-of-two
// alignment that is a multiple of `sizeof(void*)` (the callers pass a 64-byte cache line, which
// satisfies both), it returns an error code instead of a pointer, and it zero-initialises the slot
// it is given. The precondition is checked rather than assumed, so a future caller with a smaller
// or odd alignment fails as bad_alloc instead of an unnoticed EINVAL.
[[nodiscard]] inline void* aligned_allocate(std::size_t size, std::align_val_t alignment) {
    const auto align = static_cast<std::size_t>(alignment);
#if defined(_MSC_VER)
    void* pointer = _aligned_malloc(size == 0 ? 1 : size, align);
#else
    const std::size_t rounded = ((size == 0 ? 1 : size) + align - 1) / align * align;
#if defined(__ANDROID__) && __ANDROID_API__ < 28
    const bool posix_ready = align != 0 && align % sizeof(void*) == 0 && (align & (align - 1)) == 0;
    void* pointer = nullptr;
    if (!posix_ready || ::posix_memalign(&pointer, align, rounded) != 0) {
        pointer = nullptr;
    }
#else
    void* pointer = std::aligned_alloc(align, rounded);
#endif
#endif
    if (pointer == nullptr) {
        throw std::bad_alloc();
    }
    return pointer;
}

inline void aligned_release(void* pointer) noexcept {
#if defined(_MSC_VER)
    _aligned_free(pointer);
#else
    std::free(pointer);
#endif
}

} // namespace tessera::detail

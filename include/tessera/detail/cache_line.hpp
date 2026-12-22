// SPDX-License-Identifier: MIT
//
// Cache-line separation for counters that different threads write (security review findings C1,
// C2, C3, C8).
//
// The problem this solves is false sharing: two atomics that different threads write, sitting in
// the same 64-byte line, make every write invalidate the other thread's copy. The counters stay
// correct either way, so no test fails and no profiler points at it - the cost is invisible
// coherence traffic on the exact paths the runtime is designed to keep cheap.
//
// Two rules keep this header honest:
//
// 1. **A group is exactly one cache line.** `alignas(64)` alone is not enough: MSVC's C4324 warns
//    whenever an alignment specifier forces padding, and this project builds with warnings as
//    errors. `CacheLine<T>` is aligned to *and* padded to exactly one sharing line, so the
//    alignment is satisfied by the size rather than by a hole, and the warning never fires.
// 2. **The sizes are fixed constants, not `std::hardware_destructive_interference_size`.** The
//    standard's value is not usable in a `static_assert` on every supported toolchain (GCC warns
//    that it is not an ABI constant). Two constants stand in for it:
//
//    - `kCacheLine` (64) is the layout unit: what a hot struct is sized and aligned to so it never
//      straddles a line (`Node`, `Vertex2D`, `InputEvent`).
//    - `kSharingLine` is the separation unit: the distance between two things that different
//      threads write. It is 64 everywhere but Apple Silicon, where the line the cores keep
//      coherent is 128 bytes (`hw.cachelinesize`), so two 64-byte groups that sit side by side
//      still share one line and still false-share. Padding to 64 there is *under*-aligning.
//      Measured on the x86-64 box (Xeon E5-2680 v4): two writers 64 bytes apart cost the same as
//      128 apart (605 ms for 2 x 10^8 increments each; 8 bytes apart costs 3,150 ms), so x86 does
//      not pay the extra padding. `TESSERA_SHARING_LINE_BYTES` overrides the value, which is how
//      the 128 layout is compiled and checked on a lane that is not Apple.
//
// Usage: declare one plain struct per writer, and wrap it.
//
//   struct UiCounters {
//       std::atomic<std::size_t> posted{0};
//       std::atomic<std::size_t> rejected{0};
//   };
//   detail::CacheLine<UiCounters> ui_;
//
// The wrapper derives from `T`, so `ui_.posted` reads and writes the counter directly, and
// `sizeof(detail::CacheLine<UiCounters>) == detail::kSharingLine` is a compile-time guarantee.

#pragma once

#include <cstddef>

namespace tessera::detail {

// The cache-line size hot structs are laid out on. See rule 2 above.
inline constexpr std::size_t kCacheLine = 64;

// The distance that keeps two threads' writes from sharing a line. See rule 2 above.
#if defined(TESSERA_SHARING_LINE_BYTES)
inline constexpr std::size_t kSharingLine = TESSERA_SHARING_LINE_BYTES;
#elif defined(__APPLE__) && defined(__aarch64__)
inline constexpr std::size_t kSharingLine = 128;
#else
inline constexpr std::size_t kSharingLine = 64;
#endif
static_assert(kSharingLine >= kCacheLine && kSharingLine % kCacheLine == 0,
              "the sharing line is a whole number of layout lines");

// `T` padded to exactly one sharing line and aligned to it. `T` must fit in one line; a group that
// outgrows it is a compile error rather than a silent straddle.
template<class T> struct alignas(kSharingLine) CacheLine : T {
    static_assert(sizeof(T) <= kSharingLine, "a cache-line group must fit in one sharing line");
    static_assert(alignof(T) <= kSharingLine, "a cache-line group must not over-align");

    // Never read or written: it exists so the size is exactly one line, which is what keeps the
    // alignment from forcing a hole (and MSVC's C4324 quiet).
    std::byte padding_[kSharingLine - sizeof(T)]{};
};

// The size and alignment are the whole point of the type, so they are asserted where the type is
// defined rather than at each use.
template<class T> [[nodiscard]] constexpr bool cache_line_is_exact() {
    return sizeof(CacheLine<T>) == kSharingLine && alignof(CacheLine<T>) == kSharingLine;
}

// The per-record ceiling (docs/design/node-cache-line-groups.md). Every record a scene node owns
// is split into groups of at most one line, by access pattern; a group that would outgrow the line
// is split again rather than allowed to straddle two. `TESSERA_CACHE_LINE_GROUP` states that for a
// group that is embedded or allocated on its own (a pointer's target, a slot of a block), and
// `TESSERA_CACHE_LINE_SLAB_GROUP` for one that also lives in an array or a slab, where it must be
// aligned to the line as well so that consecutive elements never share one. An aligned group is
// padded to exactly 64 bytes by its alignment, so it is the whole line and no field is hiding in
// the padding of the next.
inline constexpr std::size_t kRecordCeiling = kCacheLine;

template<class T> [[nodiscard]] consteval bool fits_cache_line() {
    return sizeof(T) <= kRecordCeiling && alignof(T) <= kCacheLine;
}

// The bytes a standard container adds here over its size in a shipping build. MSVC's Debug library
// (`_ITERATOR_DEBUG_LEVEL` 2) keeps an 8-byte iterator-checking pointer in every container, so a
// record that holds one inline is that much larger there although no member of ours grew. A budget
// for a record on its own heap block adds this measured growth, which is zero everywhere else, and
// so still fails in every configuration when the record itself grows. Do not use it for a record
// that is placed by a fixed stride (a `NodeParts` slot): that one must fit in every build.
inline constexpr std::size_t kShippingVectorBytes = 24;
template<class Container>
[[nodiscard]] consteval std::size_t container_growth(std::size_t shipping_bytes) {
    return sizeof(Container) > shipping_bytes ? sizeof(Container) - shipping_bytes : 0;
}

// `growth` is the sum of `container_growth` over the containers `T` holds inline: `T` is one line,
// or the whole lines that one line plus the growth rounds up to.
template<class T> [[nodiscard]] consteval bool is_slab_group(std::size_t growth = 0) {
    const std::size_t lines = (kRecordCeiling + growth + kCacheLine - 1) / kCacheLine;
    return sizeof(T) == lines * kCacheLine && alignof(T) == kCacheLine;
}

} // namespace tessera::detail

#define TESSERA_CACHE_LINE_GROUP(T)                                                                \
    static_assert(::tessera::detail::fits_cache_line<T>(),                                         \
                  #T " is a per-node record group: it must fit one 64-byte cache line")
// The optional second argument is the `growth` of `is_slab_group`.
#define TESSERA_CACHE_LINE_SLAB_GROUP(T, ...)                                                      \
    static_assert(::tessera::detail::is_slab_group<T>(__VA_ARGS__),                                \
                  #T " lives in an array or a slab: it must be exactly one aligned cache line")

// MSVC's C4324 ("structure was padded due to alignment specifier") fires on any struct that
// *contains* a cache-line-aligned member, because the containing struct inherits the alignment and
// its own size is then rounded up. That padding is the entire point of this header, so the warning
// is suppressed - narrowly, around the declaration that holds the groups, and with the reason
// stated at each use. This is the one case the code-style rule "fix warnings instead of adding
// blanket suppressions" allows: the warning describes the intended design, not a defect.
#if defined(_MSC_VER)
#define TESSERA_CACHE_LINE_BEGIN _Pragma("warning(push)") _Pragma("warning(disable : 4324)")
#define TESSERA_CACHE_LINE_END _Pragma("warning(pop)")
#else
#define TESSERA_CACHE_LINE_BEGIN
#define TESSERA_CACHE_LINE_END
#endif

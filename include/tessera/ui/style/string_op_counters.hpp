// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>

#if defined(TESSERA_STRING_OP_COUNTERS)
#include <atomic>
#endif

namespace tessera::ui::style {

// Which identifier string operation ran (ADR-086 section 7, slice 86c): the steady frame should
// intern no new identifier and construct no identifier string. Counters are compiled in only for
// test builds (TESSERA_STRING_OP_COUNTERS=ON, the dev/ci/vs presets), so a release build pays
// nothing; the parse_* rows are counted separately in parse_counters.hpp.
enum class StringOpKind : std::uint8_t {
    InternSymbol,      // a new name inserted into SymbolTable
    InternClassList,   // a new class attribute value inserted into ClassListTable
    InternElementKind, // a new custom element kind inserted into the ElementKind table
    IdentifierString,  // an identifier std::string constructed from a view to own it
};

inline constexpr std::size_t kStringOpKindCount = 4;

#if defined(TESSERA_STRING_OP_COUNTERS)

inline constexpr bool kStringOpCountersEnabled = true;

// Relaxed atomics: a count is a measurement, not a synchronization point.
inline std::atomic<std::uint64_t> g_string_op_counts[kStringOpKindCount] = {};

inline void count_string_op(StringOpKind kind) noexcept {
    g_string_op_counts[static_cast<std::size_t>(kind)].fetch_add(1, std::memory_order_relaxed);
}

[[nodiscard]] inline std::uint64_t string_op_count(StringOpKind kind) noexcept {
    return g_string_op_counts[static_cast<std::size_t>(kind)].load(std::memory_order_relaxed);
}

inline void reset_string_op_counts() noexcept {
    for (auto& count : g_string_op_counts) {
        count.store(0, std::memory_order_relaxed);
    }
}

#else

inline constexpr bool kStringOpCountersEnabled = false;

inline void count_string_op(StringOpKind) noexcept {}

[[nodiscard]] inline std::uint64_t string_op_count(StringOpKind) noexcept {
    return 0;
}

inline void reset_string_op_counts() noexcept {}

#endif

} // namespace tessera::ui::style

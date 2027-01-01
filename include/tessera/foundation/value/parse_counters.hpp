// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>

#if defined(TESSERA_PARSE_COUNTERS)
#include <atomic>
#endif

namespace tessera::ui::style {

// Which value grammar a parse call read. The counters exist so a test can assert that a steady
// frame parses no style value at all (ADR-085 measurement gate 1, ADR-086 gate 1): a style value
// should be parsed where it is authored, not at every paint. `Css` counts CSS tokenizer
// constructions, the entry of every stylesheet and selector parse, so a test can assert that an
// app whose sheets are build-time tables parses no CSS at startup or per frame (issue #1942).
enum class ParseKind : std::uint8_t { Color, Length, Number, Time, Css };

inline constexpr std::size_t kParseKindCount = 5;

#if defined(TESSERA_PARSE_COUNTERS)

// Compiled in only with -DTESSERA_PARSE_COUNTERS=ON (the dev and ci presets), so a release build
// pays nothing. Relaxed atomics: a count is a measurement, not a synchronization point.
inline constexpr bool kParseCountersEnabled = true;

inline std::atomic<std::uint64_t> g_parse_counts[kParseKindCount] = {};

inline void count_parse(ParseKind kind) noexcept {
    g_parse_counts[static_cast<std::size_t>(kind)].fetch_add(1, std::memory_order_relaxed);
}

[[nodiscard]] inline std::uint64_t parse_count(ParseKind kind) noexcept {
    return g_parse_counts[static_cast<std::size_t>(kind)].load(std::memory_order_relaxed);
}

inline void reset_parse_counts() noexcept {
    for (auto& count : g_parse_counts) {
        count.store(0, std::memory_order_relaxed);
    }
}

#else

inline constexpr bool kParseCountersEnabled = false;

inline void count_parse(ParseKind) noexcept {}

[[nodiscard]] inline std::uint64_t parse_count(ParseKind) noexcept {
    return 0;
}

inline void reset_parse_counts() noexcept {}

#endif

} // namespace tessera::ui::style

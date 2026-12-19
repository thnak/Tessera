// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/class_list.hpp"
#include "tessera/foundation/value/symbol.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

// Build-time names (ADR-086, ADR-120): the symbols and class lists a generated project uses are
// constants the generator wrote into the code, not strings interned at start-up.
//
// A static id is the name's own hash with the top bit set (`kStaticBit`), so it is the same in
// every translation unit and every module without a shared counter, and a name needs no table to
// have an id. Dynamic ids are dense counters below the top bit, so the two ranges never meet. The
// price of a content id is a possible collision between two different names (31 bits): the
// generator checks the names of a whole module and rejects a collision at build time
// (`TESSERA_CODEGEN_NAME_COLLISION`), and an install that meets a held id with another name is
// refused at run time (`install_*` returns false).
//
// A component's names are constexpr data in its header. Installing them allocates nothing: the
// process registry (a fixed open-addressing table of pointers, in static storage) keeps pointers to
// the entries. Once installed, `symbols()` and `class_lists()` answer a name that is in a table
// with its static id, in one probe, so a string setter and a generated constant agree and neither
// allocates for a known name.
namespace tessera::ui::style {

inline constexpr std::uint32_t kStaticBit = 0x80000000U;

namespace detail {

[[nodiscard]] constexpr std::uint32_t fnv1a31(std::string_view text, std::uint32_t seed) noexcept {
    std::uint32_t hash = seed;
    for (const char c : text) {
        hash ^= static_cast<std::uint8_t>(c);
        hash *= 16777619U;
    }
    return hash & ~kStaticBit;
}

inline constexpr std::uint32_t kSymbolSeed = 2166136261U;
inline constexpr std::uint32_t kClassSeed = 0x9E3779B9U;

[[nodiscard]] constexpr bool class_blank(std::string_view text) noexcept {
    for (const char c : text) {
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r' && c != '\f' && c != '\v') {
            return false;
        }
    }
    return true;
}

// A string literal as a template argument, so a generated constant is evaluated by the compiler.
template<std::size_t N> struct FixedText {
    char data[N]{};
    constexpr FixedText(const char (&text)[N]) noexcept {
        for (std::size_t i = 0; i < N; ++i) {
            data[i] = text[i];
        }
    }
    [[nodiscard]] constexpr std::string_view view() const noexcept {
        return std::string_view(data, N - 1);
    }
};

} // namespace detail

[[nodiscard]] constexpr bool is_static(Symbol symbol) noexcept {
    return (static_cast<std::uint32_t>(symbol) & kStaticBit) != 0;
}
[[nodiscard]] constexpr bool is_static(ClassList list) noexcept {
    return (static_cast<std::uint32_t>(list) & kStaticBit) != 0;
}

// The static symbol of `name`; `Symbol::None` for the empty name, exactly as `intern` answers it.
[[nodiscard]] constexpr Symbol static_symbol(std::string_view name) noexcept {
    return name.empty()
               ? Symbol::None
               : static_cast<Symbol>(kStaticBit | detail::fnv1a31(name, detail::kSymbolSeed));
}

// The static handle of a whole `class` attribute value, spelled exactly as it is written: the
// dynamic table answers the same handle for the same bytes, so `"a  b"` and `"a b"` stay two
// handles with equal tokens, as they are today.
[[nodiscard]] constexpr ClassList static_class_list(std::string_view text) noexcept {
    return detail::class_blank(text)
               ? ClassList::None
               : static_cast<ClassList>(kStaticBit | detail::fnv1a31(text, detail::kClassSeed));
}

// What generated code writes: `kSymbol<"card">`, `kClassList<"card primary">`. The value is a
// constant of the translation unit, never computed at run time.
template<detail::FixedText Text> inline constexpr Symbol kSymbol = static_symbol(Text.view());
template<detail::FixedText Text>
inline constexpr ClassList kClassList = static_class_list(Text.view());

struct StaticSymbolEntry {
    std::string_view name;
    Symbol symbol = Symbol::None;
};

struct StaticClassListEntry {
    std::string_view text;
    ClassList handle = ClassList::None;
    std::span<const Symbol> tokens;
};

// Installs a component's names for the process. The entries must outlive the process (constexpr
// data of a header); the call allocates nothing. False when an entry's id is already held by a
// different name, when a name was interned dynamically earlier (its dynamic id would disagree with
// the constant), or when the registry is full; entries before the failing one stay installed.
// Installing the same entries twice is a no-op that answers true.
[[nodiscard]] bool install_static_symbols(std::span<const StaticSymbolEntry> entries);
[[nodiscard]] bool install_static_class_lists(std::span<const StaticClassListEntry> entries);
// What a generated header calls: installs both and, on a refusal, reports it on stderr and
// terminates. A project whose constants disagree with each other cannot run correctly, so failing
// at start-up is the safe answer; the generator rejects every collision it can see beforehand.
bool install_static_names_or_terminate(std::span<const StaticSymbolEntry> symbols,
                                       std::span<const StaticClassListEntry> classes) noexcept;

// What the installed tables hold; zero before any install.
[[nodiscard]] std::size_t static_symbol_count() noexcept;
[[nodiscard]] std::size_t static_class_list_count() noexcept;

// Lookups into the installed entries, one probe each and allocation-free. These back
// `SymbolTable` and `ClassListTable`; a pass reads symbols, not these.
[[nodiscard]] Symbol find_static_symbol(std::string_view name) noexcept;
[[nodiscard]] std::string_view static_symbol_name(Symbol symbol) noexcept;
[[nodiscard]] ClassList find_static_class_list(std::string_view text) noexcept;
[[nodiscard]] const StaticClassListEntry* static_class_list_entry(ClassList list) noexcept;

} // namespace tessera::ui::style

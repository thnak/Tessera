// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <unordered_map>

namespace tessera::ui::style {

// A small integer naming an interned identifier (ADR-086): a class, an id, a tag, a part. Equal
// symbols from one table are equal names, so a pass compares four bytes instead of a string.
enum class Symbol : std::uint32_t { None = 0 };

// The append-only name table behind `Symbol`. Interning happens at the boundary where a name enters
// the runtime (a stylesheet load, a setter, a generated call), on the UI thread; nothing after the
// boundary needs the characters, so the passes read symbols only.
//
// A symbol is never reused for a different name within a table's lifetime, so a symbol held by a
// node or a selector stays valid however many more names are interned. The empty name is
// `Symbol::None`.
//
// Thread-safe: a lookup takes a shared lock and a new name an exclusive one, so a stylesheet
// compiled on a worker and a scene captured on the UI thread may intern concurrently. Matching
// never takes the lock, because it compares symbols and not text.
//
// The process-wide table also answers the names of installed static tables (static_names.hpp): a
// name a generated project holds as a constant interns to that constant, allocation-free, and
// `name` reads it back from the table's constexpr data. A table built by hand (a test) is
// dynamic-only.
class SymbolTable {
public:
    SymbolTable() = default;
    explicit SymbolTable(bool consult_static) noexcept
        : consult_static_(consult_static) {}

    // The symbol of `name`, interning it when new. Allocates only for a name not seen before.
    [[nodiscard]] Symbol intern(std::string_view name);
    // The symbol of `name`, or `Symbol::None` when it was never interned. Never allocates; this is
    // what a matcher uses for a name it only needs to compare.
    [[nodiscard]] Symbol find(std::string_view name) const;
    // The text of `symbol`, valid for the table's lifetime; empty for `None` or a foreign symbol.
    [[nodiscard]] std::string_view name(Symbol symbol) const noexcept;
    // Like `find` but ignoring the static tables: the install check asks it whether a name was
    // already given a dynamic id.
    [[nodiscard]] Symbol find_dynamic(std::string_view name) const;
    // Distinct names interned so far (dynamic ones; a static table's names are not counted).
    [[nodiscard]] std::size_t size() const noexcept;

private:
    bool consult_static_ = false;
    mutable std::shared_mutex mutex_;
    // A deque never moves its elements, so the views the map keys on stay valid as it grows.
    std::deque<std::string> names_;
    std::unordered_map<std::string_view, Symbol> index_;
};

// The process-wide table every selector and scene view interns into, so two symbols from different
// sources compare equal exactly when their names do. Never destroyed: a symbol outlives every
// static that might still hold one at exit.
SymbolTable& symbols();

} // namespace tessera::ui::style

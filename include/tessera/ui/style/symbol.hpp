// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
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
class SymbolTable {
public:
    // The symbol of `name`, interning it when new. Allocates only for a name not seen before.
    [[nodiscard]] Symbol intern(std::string_view name);
    // The symbol of `name`, or `Symbol::None` when it was never interned. Never allocates; this is
    // what a matcher uses for a name it only needs to compare.
    [[nodiscard]] Symbol find(std::string_view name) const;
    // The text of `symbol`, valid for the table's lifetime; empty for `None` or a foreign symbol.
    [[nodiscard]] std::string_view name(Symbol symbol) const noexcept;
    // Distinct names interned so far.
    [[nodiscard]] std::size_t size() const noexcept {
        return names_.size();
    }

private:
    // A deque never moves its elements, so the views the map keys on stay valid as it grows.
    std::deque<std::string> names_;
    std::unordered_map<std::string_view, Symbol> index_;
};

} // namespace tessera::ui::style

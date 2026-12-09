// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/symbol.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace tessera::ui::style {

// A whole `class` attribute value, interned (ADR-086 slice 4): a node stores this four-byte handle
// instead of the text, and the class symbols were split out once when the value was first seen.
// Capturing the node for style then copies symbols; it neither tokenizes nor hashes a name.
enum class ClassList : std::uint32_t { None = 0 };

// The append-only table of class attribute values. Equal text gives an equal handle, so a node that
// is given the same class string again (a re-render, a recycled row) costs one lookup and no
// allocation. Thread-safe on the same terms as `SymbolTable`. Distinct values accumulate for the
// process lifetime, so a class string built from unbounded data grows it; class strings are
// expected to be a few hundred combinations at most.
//
// The process-wide table also answers the class lists of installed static tables
// (static_names.hpp), as `SymbolTable` does for names.
class ClassListTable {
public:
    ClassListTable() = default;
    explicit ClassListTable(bool consult_static) noexcept
        : consult_static_(consult_static) {}
    // The handle for `text` (whitespace-separated class names), interning it when new. Empty or
    // all-whitespace text is `ClassList::None`.
    [[nodiscard]] ClassList intern(std::string_view text);
    // The class symbols of `list` in source order, valid for the table's lifetime.
    [[nodiscard]] std::span<const Symbol> symbols_of(ClassList list) const noexcept;
    // The text `list` was interned from; empty for `None`.
    [[nodiscard]] std::string_view text(ClassList list) const noexcept;
    // The handle `intern` would answer from the dynamic entries only (empty for a static text).
    [[nodiscard]] ClassList find_dynamic(std::string_view text) const;
    [[nodiscard]] std::size_t size() const noexcept;

private:
    bool consult_static_ = false;
    struct Entry {
        std::string text;
        std::vector<Symbol> tokens;
    };
    mutable std::shared_mutex mutex_;
    // A deque never moves its elements, so the views the map keys on and the spans handed out stay
    // valid as it grows.
    std::deque<Entry> entries_;
    std::unordered_map<std::string_view, ClassList> index_;
};

// The process-wide table, never destroyed (see `symbols()`).
ClassListTable& class_lists();

} // namespace tessera::ui::style

// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/core/typed_value.hpp"
#include "tessera/ui/style/values/aggregate_values.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace tessera::ui::style {

// The sheet-local and process-wide value tables typed values index (ADR-085). This is the heavy
// half of the typed-value model: it holds every aggregate type by value, so only the code that
// reads or builds table entries includes it. The eight-byte `ComputedValue` itself is
// `typed_value.hpp`, the parse and print entry points are `typed_parse.hpp`, and a header that only
// names a table pointer forward-declares `struct TypedTables;`. Interned keywords. One shared space
// for every property (owner decision, ADR-085): a keyword is stored lower case, so `Auto` and
// `auto` are one entry, and a value compares by index.
class KeywordTable {
public:
    [[nodiscard]] std::uint32_t intern(std::string_view keyword);
    [[nodiscard]] std::string_view text(std::uint32_t index) const;
    [[nodiscard]] std::size_t size() const noexcept {
        return keywords_.size();
    }

private:
    // `std::deque` keeps every returned text view valid when the table grows: the inline tables
    // (slice 7b) are append-only and process-wide, so a reader may hold a view across interning.
    std::deque<std::string> keywords_;
    std::unordered_map<std::string, std::uint32_t> index_;
};

// Colours are always a float RGBA entry (owner decision, ADR-085), deduplicated by exact bits so a
// colour never changes on its way through the table.
class ColorTable {
public:
    [[nodiscard]] std::uint32_t intern(const ColorRgba& color);
    [[nodiscard]] const ColorRgba& at(std::uint32_t index) const;
    [[nodiscard]] std::size_t size() const noexcept {
        return colors_.size();
    }

private:
    std::deque<ColorRgba> colors_;
    std::unordered_map<std::string, std::uint32_t> index_;
};

// Parsed aggregate values (ADR-085 slice 5), deduplicated by kind and trimmed text so the table
// order is deterministic and equal declarations share one index. The text is kept for
// `value_to_text` and for the text-keyed consumer caches; the parsed value is what steady-frame
// consumers read.
class AggregateTable {
public:
    struct Entry {
        AggregateKind kind = AggregateKind::None;
        std::string text;
        AggregateValue value;
    };

    [[nodiscard]] std::uint32_t intern(AggregateKind kind, std::string_view text,
                                       AggregateValue value);
    [[nodiscard]] std::optional<std::uint32_t>
    parse_and_intern(AggregateKind kind, std::string_view text, bool count = true);
    [[nodiscard]] const Entry& at(std::uint32_t index) const;
    [[nodiscard]] std::size_t size() const noexcept {
        return entries_.size();
    }
    [[nodiscard]] bool equals(const AggregateTable& other) const;

private:
    // Deque: an inline aggregate pointer stays valid when the process-wide table grows (slice 7b).
    std::deque<Entry> entries_;
    std::unordered_map<std::string, std::uint32_t> index_;
};

// The tables typed values index into; they travel with the prepared stylesheet.
struct TypedTables {
    KeywordTable keywords;
    ColorTable colors;
    AggregateTable aggregates;
};

// The process-wide append-only tables that inline typed values index (ADR-085 slice 7b). A node's
// inline declaration has no sheet handle, so a colour or aggregate value parsed by an inline
// setter indexes this table instead of `PreparedStyleSheet`'s local one; an inline keyword is an
// ADR-086 `Symbol` (carried directly in the payload). UI thread only: like every style mutation,
// interning happens on the thread that owns the scene; the table is never destroyed so a style
// read after a static teardown stays valid. Append-only: distinct inline values accumulate for the
// process lifetime. Defined in `tessera_scene` (`inline_value_tables.cpp`), which both the scene
// and the style library link.
[[nodiscard]] TypedTables& inline_typed_tables();

} // namespace tessera::ui::style

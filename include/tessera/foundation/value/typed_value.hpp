// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/property_id.hpp"

#include <bit>
#include <cstdint>

namespace tessera::ui::style {

// What a typed value holds (ADR-085 section 2). `Ref` is an index into the immutable aggregate
// table (background/mask layers, shadows, filters and transforms; slice 5).
enum class ValueTag : std::uint8_t {
    None,    // no value (an absent declaration)
    Keyword, // payload: an index into `TypedTables::keywords`
    Number,  // payload: f32 bits
    Integer, // payload: int32 bits
    Length,  // payload: f32 bits, in `unit` (resolved from any length unit below)
    Percent, // payload: f32 bits, 0 to 100 scale as written
    Color,   // payload: an index into `TypedTables::colors` (always a float RGBA entry)
    Time,    // payload: f32 bits, in `unit` (s or ms, as written)
    Angle,   // payload: f32 bits, in `unit` (deg)
    Symbol,  // payload: an ADR-086 symbol
    Ref,     // payload: an index into an aggregate table
    // Self-contained inline values (ADR-085 slice 7b): payloads index the process-wide append-only
    // `inline_typed_tables()` instead of a sheet-local table, so a Node can carry a typed keyword,
    // colour or aggregate with no sheet handle and no owned value text.
    InlineKeyword, // payload: an index into the inline keyword table
    InlineColor,   // payload: an index into the inline float-RGBA colour table
    InlineRef,     // payload: an index into the inline aggregate table
};

// The length unit a `ValueTag::Length` value is in. `px` resolves without a context; the relative
// units (ADR-085 slice 7f) are typed at prepare and resolved by the consumer that owns the context
// (the cascade for `em`/`rem`/`pt`, layout for viewport and container units), so no text parser
// runs on a frame or layout path. Appended after the original four so existing blob values stay
// valid.
enum class Unit : std::uint8_t {
    None,
    Px,
    Deg,
    Seconds,
    Millis,
    Em,
    Rem,
    Pt,
    Cqw,
    Cqh,
    Cqi,
    Cqb,
    Cqmin,
    Cqmax,
    Vw,
    Vh,
    Vmin,
    Vmax,
    Svw,
    Svh,
    Svmin,
    Svmax,
    Lvw,
    Lvh,
    Lvmin,
    Lvmax,
    Dvw,
    Dvh,
    Dvmin,
    Dvmax,
    // Colour values only: written in a modern syntax (lab(), oklch(), color(), color-mix(),
    // relative colour), which makes a transition interpolate in oklab (issue #1313).
    ModernColor,
};

// One declared value, eight bytes. The payload's meaning follows `tag`.
struct ComputedValue {
    PropertyId id = PropertyId::Count;
    ValueTag tag = ValueTag::None;
    Unit unit = Unit::None;
    std::uint32_t payload = 0;

    [[nodiscard]] float as_float() const noexcept;
    bool operator==(const ComputedValue&) const = default;

    // Self-contained scalar constructors for generated inline style setters (ADR-085 slice 6):
    // their payload carries the value directly, so no sheet table is needed. Table-backed kinds
    // (keyword, colour, aggregate) are parsed at the call site by the string setter instead.
    [[nodiscard]] static constexpr ComputedValue px(float value) noexcept {
        return length(value, Unit::Px);
    }
    [[nodiscard]] static constexpr ComputedValue percent(float value) noexcept {
        return scalar(ValueTag::Percent, Unit::None, value);
    }
    [[nodiscard]] static constexpr ComputedValue number(float value) noexcept {
        return scalar(ValueTag::Number, Unit::None, value);
    }
    [[nodiscard]] static constexpr ComputedValue integer(std::int32_t value) noexcept {
        ComputedValue out;
        out.tag = ValueTag::Integer;
        out.payload = static_cast<std::uint32_t>(value);
        return out;
    }
    [[nodiscard]] static constexpr ComputedValue seconds(float value) noexcept {
        return scalar(ValueTag::Time, Unit::Seconds, value);
    }
    [[nodiscard]] static constexpr ComputedValue millis(float value) noexcept {
        return scalar(ValueTag::Time, Unit::Millis, value);
    }
    [[nodiscard]] static constexpr ComputedValue deg(float value) noexcept {
        return scalar(ValueTag::Angle, Unit::Deg, value);
    }

private:
    [[nodiscard]] static constexpr ComputedValue scalar(ValueTag kind, Unit unit_value,
                                                        float value) noexcept {
        ComputedValue out;
        out.tag = kind;
        out.unit = unit_value;
        out.payload = std::bit_cast<std::uint32_t>(value);
        return out;
    }
    [[nodiscard]] static constexpr ComputedValue length(float value, Unit unit_value) noexcept {
        return scalar(ValueTag::Length, unit_value, value);
    }
};

static_assert(sizeof(ComputedValue) == 8, "a typed value is eight bytes (ADR-085)");

} // namespace tessera::ui::style

// SPDX-License-Identifier: MIT
//
// One parsed CSS length value, shared by the formatting contexts (ADR-143). No engine header is
// needed to include it.

#pragma once

#include <cstdint>
#include <optional>

namespace tessera::ui::layout {

// A parsed `width`/`height`/`margin`/... value. `Invalid` is what every caller treats as "no
// declaration" (or the CSS `undefined` keyword), which is why an unparseable value
// and a missing one behave the same.
struct Length {
    enum class Kind : std::uint8_t {
        Invalid,
        Auto,
        Points,
        Percent,
        // A math function that still needs the percentage basis; `value` is a handle
        // (calc_length.hpp). It depends on the basis, so `is_percent()` is true for it.
        Calc,
    };

    Kind kind = Kind::Invalid;
    float value = 0.0f;

    constexpr Length() = default;
    constexpr Length(Kind kind_value, float raw)
        : kind(kind_value),
          value(raw) {}
    // Implicit: a bare float is a point length (hand-built test styles and `Edges{...}`).
    constexpr Length(float points_value)
        : kind(Kind::Points),
          value(points_value) {}

    [[nodiscard]] static constexpr Length points(float points_value) {
        return Length{Kind::Points, points_value};
    }
    [[nodiscard]] static constexpr Length percent(float fraction) {
        return Length{Kind::Percent, fraction};
    }
    [[nodiscard]] static constexpr Length auto_value() {
        return Length{Kind::Auto, 0.0f};
    }

    [[nodiscard]] constexpr bool is_points() const noexcept {
        return kind == Kind::Points;
    }
    [[nodiscard]] constexpr bool is_percent() const noexcept {
        return kind == Kind::Percent || kind == Kind::Calc;
    }
    [[nodiscard]] constexpr bool is_auto() const noexcept {
        return kind == Kind::Auto;
    }
    [[nodiscard]] constexpr bool is_defined() const noexcept {
        return kind == Kind::Points || is_percent();
    }
    friend constexpr bool operator==(const Length&, const Length&) = default;
};

} // namespace tessera::ui::layout

// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <string_view>

// The typed `clip-path` basic-shape value (ADR-085 slice 7): parsed once at prepare (or at an
// inline setter), stored in the aggregate table, and resolved against the painted box by the
// consumer that knows it. Lengths keep their percentage flag until then, so no steady frame
// re-parses the authored text (paint, scene style sync and animation all read this record).
// `url()`/`path()` stay unsupported text fallbacks, as does a polygon past the renderer's vertex
// bound (`kMaxClipPolygonVertices`).
namespace tessera::ui::style {

struct ClipPathLength {
    float value = 0.0f;
    bool percent = false;

    [[nodiscard]] bool operator==(const ClipPathLength&) const = default;
};

// Matches `rendering::gpu::clip::kMaxPolygonVertices` (256); a larger polygon is handled by the
// paint fallback parser (which degrades it to its bounding box).
inline constexpr std::size_t kMaxClipPolygonVertices = 256;

struct ClipPathValue {
    enum class Kind : std::uint8_t { None, Inset, Circle, Ellipse, Polygon };

    Kind kind = Kind::None;
    // `inset()`: sides top/right/bottom/left (0..3) and corner radii TL/TR/BR/BL (4..7), already
    // expanded from the 1-to-4 CSS shorthand.
    // `circle()`: radius (0), centre x (1), centre y (2).
    // `ellipse()`: radius x (0), radius y (1), centre x (2), centre y (3).
    std::array<ClipPathLength, 8> lengths{};
    bool even_odd = false;
    // Whether the source inset carried a `round` clause (the serializer keeps it so a round trip
    // stays stable).
    bool rounded = false;
    // `polygon()`: vertices in source order, x then y.
    std::size_t vertex_count = 0;
    std::array<float, kMaxClipPolygonVertices * 2> polygon{};
    std::bitset<kMaxClipPolygonVertices * 2> polygon_percent{};

    [[nodiscard]] bool operator==(const ClipPathValue&) const = default;
    [[nodiscard]] bool is_none() const noexcept {
        return kind == Kind::None;
    }
    [[nodiscard]] ClipPathLength at(std::size_t index) const noexcept {
        return lengths[index];
    }
    [[nodiscard]] ClipPathLength vertex(std::size_t index) const noexcept {
        return ClipPathLength{polygon[index], polygon_percent.test(index)};
    }
};

struct ClipPathValueResult {
    ClipPathValue value;
    bool unsupported = false;
    bool invalid = false;
};

// Parses the CSS `clip-path` basic-shape subset without a reference box: shapes keep their
// lengths and percentages; `none` is `Kind::None`; `url()`/`path()` set `unsupported`; malformed
// input sets `invalid`.
[[nodiscard]] ClipPathValueResult parse_clip_path_value(std::string_view value);

// True when `value` is a basic shape interpolable with the typed interpolator (a non-none shape,
// and for a polygon within the fixed vertex bound).
[[nodiscard]] bool clip_path_value_interpolable(const ClipPathValue& value) noexcept;

} // namespace tessera::ui::style

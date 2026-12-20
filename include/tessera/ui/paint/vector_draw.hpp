// SPDX-License-Identifier: MIT
//
// `VectorDraw`: one resolved embedded-vector draw emitted by the paint pass. Split out of
// `paint_sink.hpp` (which is at its line budget), like `image_draw.hpp`.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/rhi/geometry.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace tessera::ui::paint {

namespace rhi = tessera::rendering::rhi;

// CSS override state for `fill`/`stroke` on a `Path` node (issue #1883 slice 6). Absent keeps the
// paint baked into the SVG document, none clears it, color replaces it.
enum class VectorPaintOverride : std::uint8_t { absent = 0, none = 1, color = 2 };

// One resolved vector-asset draw emitted by the paint pass. Coordinates are absolute device pixels:
// `rect` is the node's content box (border box inset by padding) and the whole document is mapped
// into it. `asset` is a borrowed embedded-asset name (valid for the duration of draw_vector).
//
// Raster sizing: extents are device pixels (both 0 = rect x sink scale; one axis derives the
// other from the document aspect); `scale` > 0 overrides the sink scale; explicit size wins.
// `tint` multiplies sampled colors (alpha includes node + payload opacity); CSS overrides are
// applied to the document's shape paint before rasterization and are therefore outside the tint.
struct VectorDraw {
    rhi::Rect rect;
    std::string_view asset;
    std::uint32_t raster_width = 0;
    std::uint32_t raster_height = 0;
    float scale = 0.0f;
    rhi::Color tint{1.0f, 1.0f, 1.0f, 1.0f};
    // CSS paint overrides (issue #1883 slice 6). Colors are pre-resolved 8-bit RGBA (currentColor
    // already resolved against the node's color by the paint pass).
    VectorPaintOverride fill = VectorPaintOverride::absent;
    rendering::path::Rgba8 fill_color{};
    VectorPaintOverride stroke = VectorPaintOverride::absent;
    rendering::path::Rgba8 stroke_color{};
    // Optional stroke width and line cap; absent keeps the SVG's own values.
    std::optional<float> stroke_width;
    std::optional<rendering::path::LineCap> stroke_cap;
    // Path `tint_current_color` with a CSS color override: bake the node's color into the
    // document's white paints instead of tinting the whole texture, so override colors stay exact.
    std::optional<rendering::path::Rgba8> current_color;
    // CSS `d` (issue #1322): absolute segments that replace the decoded document's geometry. Empty
    // keeps the asset. The span borrows for the draw call; a sink that records the draw copies it,
    // and the paint cache never stores a draw with a geometry or dash override.
    std::span<const rendering::path::PathSegment> segments;
    // CSS `stroke-dasharray`/`stroke-dashoffset` on the drawn stroke. Empty leaves the stroke
    // solid; `dash_offset` shifts the pattern's phase.
    std::span<const float> dash;
    float dash_offset = 0.0f;

    // True when the draw carries state the paint cache's op encoding cannot hold. Such a record is
    // painted live and never replayed (the recorder keeps the node's base record out of the cache).
    [[nodiscard]] bool has_geometry_override() const noexcept {
        return !segments.empty() || !dash.empty();
    }
};

// Fixed 20-byte encoding of a VectorDraw's overrides for `DrawAssetOp` (the paint cache's op size
// budget is 112 bytes, so the fields are packed rather than stored inline). Bit layout of `flags`:
// bits 0-1 fill state, 2-3 stroke state, 4-6 cap (0 absent, 1 butt, 2 round, 3 square), 7 width
// present, 8 current_color present.
struct VectorPaintOverrideData {
    std::uint32_t flags = 0;
    rendering::path::Rgba8 fill{};
    rendering::path::Rgba8 stroke{};
    rendering::path::Rgba8 current_color{};
    float stroke_width = 0.0f;

    [[nodiscard]] bool operator==(const VectorPaintOverrideData& other) const noexcept {
        const auto same = [](const rendering::path::Rgba8& a, const rendering::path::Rgba8& b) {
            return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
        };
        return flags == other.flags && stroke_width == other.stroke_width &&
               same(fill, other.fill) && same(stroke, other.stroke) &&
               same(current_color, other.current_color);
    }
};

[[nodiscard]] inline VectorPaintOverrideData
encode_vector_overrides(const VectorDraw& draw) noexcept {
    VectorPaintOverrideData data;
    data.flags =
        static_cast<std::uint32_t>(draw.fill) | (static_cast<std::uint32_t>(draw.stroke) << 2U);
    if (draw.stroke_cap.has_value()) {
        data.flags |= (static_cast<std::uint32_t>(*draw.stroke_cap) + 1U) << 4U;
    }
    if (draw.stroke_width.has_value()) {
        data.flags |= 1U << 7U;
        data.stroke_width = *draw.stroke_width;
    }
    if (draw.current_color.has_value()) {
        data.flags |= 1U << 8U;
        data.current_color = *draw.current_color;
    }
    data.fill = draw.fill_color;
    data.stroke = draw.stroke_color;
    return data;
}

inline void decode_vector_overrides(const VectorPaintOverrideData& data,
                                    VectorDraw& draw) noexcept {
    draw.fill = static_cast<VectorPaintOverride>(data.flags & 3U);
    draw.stroke = static_cast<VectorPaintOverride>((data.flags >> 2U) & 3U);
    draw.fill_color = data.fill;
    draw.stroke_color = data.stroke;
    const std::uint32_t cap = (data.flags >> 4U) & 7U;
    if (cap == 0U) {
        draw.stroke_cap.reset();
    } else {
        draw.stroke_cap = static_cast<rendering::path::LineCap>(cap - 1U);
    }
    if ((data.flags & (1U << 7U)) != 0U) {
        draw.stroke_width = data.stroke_width;
    } else {
        draw.stroke_width.reset();
    }
    if ((data.flags & (1U << 8U)) != 0U) {
        draw.current_color = data.current_color;
    } else {
        draw.current_color.reset();
    }
}

} // namespace tessera::ui::paint

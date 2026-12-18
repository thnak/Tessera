// SPDX-License-Identifier: MIT
//
// Applies CSS `fill`/`stroke`/`stroke-width`/`stroke-linecap` overrides to a decoded SVG document
// (issue #1883 slice 6). Shared by the GPU batched sink and the CPU reference sink so both derive
// the same shapes.

#pragma once

#include "tessera/rendering/path/svg_loader.hpp"
#include "tessera/rendering/path/svg_texture.hpp"
#include "tessera/ui/paint/vector_draw.hpp"

#include <bit>
#include <cmath>
#include <cstdint>

namespace tessera::ui::paint {

namespace path = tessera::rendering::path;

[[nodiscard]] inline bool has_vector_paint_overrides(const VectorDraw& draw) noexcept {
    return draw.fill != VectorPaintOverride::absent || draw.stroke != VectorPaintOverride::absent ||
           draw.stroke_width.has_value() || draw.stroke_cap.has_value() ||
           draw.current_color.has_value();
}

[[nodiscard]] inline std::uint8_t multiply_alpha(std::uint8_t lhs, std::uint8_t rhs) noexcept {
    constexpr float kScale = 1.0f / 255.0f;
    return static_cast<std::uint8_t>(
        std::lround(static_cast<float>(lhs) * static_cast<float>(rhs) * kScale));
}

[[nodiscard]] inline path::Rgba8 bake_current_color(path::Rgba8 paint,
                                                    const path::Rgba8& color) noexcept {
    paint.r = color.r;
    paint.g = color.g;
    paint.b = color.b;
    paint.a = multiply_alpha(paint.a, color.a);
    return paint;
}

// Returns a derived document whose shapes carry the draw's CSS overrides. Without overrides the
// caller keeps the decoded document untouched (byte-identical fast path). CSS overrides beat the
// Path props baked into the SVG; a `fill`/`stroke` override replaces the shape paint, and a
// stroke width/cap updates an existing stroke or a CSS-stroke-created one. A stroke width of 0
// removes the stroke (CSS paints no stroke; the path seam requires a positive width).
[[nodiscard]] inline path::SvgDocument apply_vector_paint_overrides(const path::SvgDocument& source,
                                                                    const VectorDraw& draw) {
    path::SvgDocument derived = source;
    for (path::PathShape& shape : derived.shapes) {
        path::PaintStyle& paint = shape.paint;
        if (draw.current_color.has_value()) {
            // `currentColor` only recolours solid paints; a gradient paint server keeps its own
            // stops (the synthesized document never mixes `currentColor` with a gradient).
            if (paint.fill.has_value() && !paint.fill_gradient.has_value()) {
                paint.fill = bake_current_color(*paint.fill, *draw.current_color);
            }
            if (paint.stroke.has_value() && !paint.stroke_gradient.has_value()) {
                paint.stroke->color = bake_current_color(paint.stroke->color, *draw.current_color);
            }
        }
        if (draw.fill == VectorPaintOverride::none) {
            paint.fill.reset();
            paint.fill_gradient.reset();
        } else if (draw.fill == VectorPaintOverride::color) {
            paint.fill = draw.fill_color;
            paint.fill_gradient.reset();
        }

        if (draw.stroke == VectorPaintOverride::none) {
            paint.stroke.reset();
            paint.stroke_gradient.reset();
            continue;
        }
        const bool stroke_color = draw.stroke == VectorPaintOverride::color;
        if (!paint.stroke.has_value() && !stroke_color) {
            continue; // a width/cap alone has no stroke colour to paint
        }
        if (!paint.stroke.has_value()) {
            path::StrokeStyle stroke;
            stroke.color = draw.stroke_color;
            stroke.width = draw.stroke_width.value_or(1.0f);
            stroke.cap = draw.stroke_cap.value_or(path::LineCap::butt);
            paint.stroke = stroke;
        } else {
            if (stroke_color) {
                paint.stroke->color = draw.stroke_color;
                paint.stroke_gradient.reset();
            }
            if (draw.stroke_width.has_value()) {
                paint.stroke->width = *draw.stroke_width;
            }
            if (draw.stroke_cap.has_value()) {
                paint.stroke->cap = *draw.stroke_cap;
            }
        }
        if (!(paint.stroke->width > 0.0f)) {
            paint.stroke.reset();
            paint.stroke_gradient.reset();
        }
    }
    return derived;
}

// Deterministic identity of a draw's override fields (FNV-1a 64 over a canonical field encoding).
[[nodiscard]] inline std::uint64_t vector_paint_override_hash(const VectorDraw& draw) noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    const auto mix = [&hash](std::uint64_t value) { hash = (hash ^ value) * 1099511628211ULL; };
    const auto mix_rgba = [&mix](const path::Rgba8& color) {
        mix(color.r);
        mix(color.g);
        mix(color.b);
        mix(color.a);
    };
    mix(static_cast<std::uint64_t>(draw.fill));
    mix_rgba(draw.fill_color);
    mix(static_cast<std::uint64_t>(draw.stroke));
    mix_rgba(draw.stroke_color);
    mix(draw.stroke_width.has_value() ? 1U : 0U);
    if (draw.stroke_width.has_value()) {
        mix(std::bit_cast<std::uint32_t>(*draw.stroke_width));
    }
    mix(draw.stroke_cap.has_value() ? static_cast<std::uint64_t>(*draw.stroke_cap) + 1U : 0U);
    mix(draw.current_color.has_value() ? 1U : 0U);
    if (draw.current_color.has_value()) {
        mix_rgba(*draw.current_color);
    }
    return hash;
}

// Texture-cache key for an overridden document: the override identity is mixed into both the
// document id and version, so distinct overrides never alias each other or the un-overridden key
// (which uses the raw content hash and version 0).
[[nodiscard]] inline path::SvgTextureKey
make_vector_override_texture_key(std::uint64_t content_hash, const VectorDraw& draw,
                                 const path::SvgDocument& derived,
                                 std::uint32_t scale_milli) noexcept {
    const std::uint64_t override_hash = vector_paint_override_hash(draw);
    const auto mix = [](std::uint64_t seed, std::uint64_t value) {
        return (seed ^ value) * 1099511628211ULL;
    };
    const std::uint64_t document_id = mix(mix(content_hash, override_hash), 0x9e3779b97f4a7c15ULL);
    const std::uint64_t version_mix = mix(mix(override_hash, content_hash), 0xc2b2ae3d27d4eb4fULL);
    const std::uint32_t document_version =
        static_cast<std::uint32_t>(version_mix ^ (version_mix >> 32U)) | 1U;
    return path::make_svg_texture_key(document_id, document_version, derived, scale_milli);
}

} // namespace tessera::ui::paint

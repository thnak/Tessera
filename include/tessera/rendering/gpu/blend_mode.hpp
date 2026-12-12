// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/gpu/color_filter.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace tessera::rendering::gpu {

// How an isolated layer composites into its backdrop (CSS Compositing 1 section 5,
// `mix-blend-mode`). `Normal` is source-over, the composite every layer already used. The other
// modes apply the spec's blend function B(cb, cs) per pixel before the source-over mix, which no
// fixed blend state can express: the fragment needs the backdrop pixel, so the composite reads
// both the layer and a copy of the backdrop (offscreen-layers.md section 5.2g).
//
// The enumerators are the values the blend shader's push constant carries (`mode` as a float), in
// this order, and the CPU twin switches on the same values, so the shader, the reference below and
// the tests cannot drift apart. `Plus` is the additive separable mode (a Tessera extension the
// spec's `<blend-mode>` grammar cannot spell on the web; it parses here because the keyword table
// is shared). The last four are the non-separable modes (hue/saturation/color/luminosity are
// defined on the HSL cylinder, not per channel).
enum class LayerBlendMode : std::uint8_t {
    Normal = 0,
    Multiply,
    Screen,
    Overlay,
    Darken,
    Lighten,
    ColorDodge,
    ColorBurn,
    HardLight,
    SoftLight,
    Difference,
    Exclusion,
    Plus,
    Hue,
    Saturation,
    Color,
    Luminosity,
};

// The push-constant block `blend_composite.frag` reads (16 bytes; the pipeline declares the
// batched2d block's larger range so a set bind recorded against one pipeline stays valid under
// the other, as with GlassPushConstants). `mode` is a LayerBlendMode id as a float.
struct BlendPushConstants {
    float region_origin_x = 0.0f;
    float region_origin_y = 0.0f;
    float region_size_x = 1.0f;
    float region_size_y = 1.0f;
    float mode = 0.0f;
    float opacity = 1.0f;
    float padding_0 = 0.0f;
    float padding_1 = 0.0f;
};

static_assert(sizeof(BlendPushConstants) == 32,
              "blend_composite push constants must match the shader's 32-byte block");

// Straight-alpha pixels are `StraightPixel` (color_filter.hpp), shared with the colour-filter
// reference: the CPU twin recovers them from its layer pair (cpu_layer.hpp) and the GPU shader
// divides the premultiplied layer back to straight alpha, so both blend in the same space.

namespace detail {

inline float lum(const StraightPixel& px) {
    return 0.3f * px.r + 0.59f * px.g + 0.11f * px.b;
}

inline float sat(const StraightPixel& px) {
    return std::max({px.r, px.g, px.b}) - std::min({px.r, px.g, px.b});
}

// Sets the saturation of `px` (keeping its luminosity) to `s` and clamps into gamut, per spec
// section 5.3. The paint pass never reads the result's alpha: the blend keeps the source alpha.
inline StraightPixel set_sat(const StraightPixel& px, float s) {
    const float l = lum(px);
    const float mn = std::min({px.r, px.g, px.b});
    const float mx = std::max({px.r, px.g, px.b});
    StraightPixel out = px;
    if (mx > mn) {
        const float inv = 1.0f / (mx - mn);
        out.r = l + (px.r - l) * s * inv;
        out.g = l + (px.g - l) * s * inv;
        out.b = l + (px.b - l) * s * inv;
    } else {
        out.r = out.g = out.b = l;
    }
    const float lo = std::min({out.r, out.g, out.b});
    if (lo < 0.0f) {
        const float k = l / (l - lo);
        out.r = l + (out.r - l) * k;
        out.g = l + (out.g - l) * k;
        out.b = l + (out.b - l) * k;
    }
    const float hi = std::max({out.r, out.g, out.b});
    if (hi > 1.0f) {
        const float k = (1.0f - l) / (hi - l);
        out.r = l + (out.r - l) * k;
        out.g = l + (out.g - l) * k;
        out.b = l + (out.b - l) * k;
    }
    return out;
}

// Sets the luminosity of `px` to `l` (keeping its saturation), the mirror of `set_sat`.
inline StraightPixel set_lum(const StraightPixel& px, float l) {
    const float d = l - lum(px);
    StraightPixel out{px.r + d, px.g + d, px.b + d, px.a};
    const float lo = std::min({out.r, out.g, out.b});
    if (lo < 0.0f) {
        const float k = l / (l - lo);
        out.r = l + (out.r - l) * k;
        out.g = l + (out.g - l) * k;
        out.b = l + (out.b - l) * k;
    }
    const float hi = std::max({out.r, out.g, out.b});
    if (hi > 1.0f) {
        const float k = (1.0f - l) / (hi - l);
        out.r = l + (out.r - l) * k;
        out.g = l + (out.g - l) * k;
        out.b = l + (out.b - l) * k;
    }
    return out;
}

inline float soft_light_component(float cb, float cs) {
    if (cs <= 0.25f) {
        return cb - (1.0f - 2.0f * cs) * cb * (1.0f - cb);
    }
    return cb + (2.0f * cs - 1.0f) * (std::sqrt(cb) - cb);
}

} // namespace detail

// The blend function B(backdrop, source) of Compositing 1 section 5 in straight alpha: the
// colour the isolated result holds before the source-over mix. Mirrors the separable and
// non-separable branches of `blend_composite.frag` so the CPU layer goldens and the shader
// measure each other.
[[nodiscard]] inline StraightPixel blend_pixels(const StraightPixel& backdrop,
                                                const StraightPixel& source, LayerBlendMode mode) {
    using namespace detail;
    const auto separable = [&](float cb, float cs) {
        switch (mode) {
        case LayerBlendMode::Multiply:
            return cb * cs;
        case LayerBlendMode::Screen:
            return cb + cs - cb * cs;
        case LayerBlendMode::Overlay:
            return cb <= 0.5f ? 2.0f * cb * cs : 1.0f - 2.0f * (1.0f - cb) * (1.0f - cs);
        case LayerBlendMode::Darken:
            return std::min(cb, cs);
        case LayerBlendMode::Lighten:
            return std::max(cb, cs);
        case LayerBlendMode::ColorDodge:
            return cs >= 1.0f ? 1.0f : std::min(1.0f, cb / std::max(1.0f - cs, 1.0e-6f));
        case LayerBlendMode::ColorBurn:
            return cs <= 0.0f ? 0.0f : std::max(0.0f, 1.0f - (1.0f - cb) / std::max(cs, 1.0e-6f));
        case LayerBlendMode::HardLight:
            return cs <= 0.5f ? 2.0f * cb * cs : 1.0f - 2.0f * (1.0f - cb) * (1.0f - cs);
        case LayerBlendMode::SoftLight:
            return soft_light_component(cb, cs);
        case LayerBlendMode::Difference:
            return std::abs(cb - cs);
        case LayerBlendMode::Exclusion:
            return cb + cs - 2.0f * cb * cs;
        case LayerBlendMode::Plus:
            return std::min(cb + cs, 1.0f);
        case LayerBlendMode::Normal:
        default:
            return cs;
        }
    };
    StraightPixel out = source;
    switch (mode) {
    case LayerBlendMode::Hue:
        out = set_lum(set_sat(source, sat(backdrop)), lum(backdrop));
        break;
    case LayerBlendMode::Saturation:
        out = set_lum(set_sat(source, sat(backdrop)), lum(source));
        break;
    case LayerBlendMode::Color:
        out = set_lum(source, lum(backdrop));
        break;
    case LayerBlendMode::Luminosity:
        out = set_lum(backdrop, lum(source));
        break;
    default:
        out.r = separable(backdrop.r, source.r);
        out.g = separable(backdrop.g, source.g);
        out.b = separable(backdrop.b, source.b);
        break;
    }
    out.a = source.a;
    return out;
}

// The isolated composite with the group `opacity` folded in (Compositing 1 section 5):
//   as' = as * opacity
//   co  = (1 - as') * Cb + (1 - ab) * Cs' + B(Cb, Cs')     (premultiplied)
//   ao  = as' + ab - as' * ab
// `backdrop` and `source` are straight alpha; the returned pixel is premultiplied colour plus
// alpha, which is what `blend_composite.frag` writes into the frame target with no blending.
[[nodiscard]] inline StraightPixel composite_blend(const StraightPixel& backdrop,
                                                   const StraightPixel& source, float opacity,
                                                   LayerBlendMode mode) {
    const float as = source.a * std::clamp(opacity, 0.0f, 1.0f);
    const StraightPixel blended =
        blend_pixels(backdrop, StraightPixel{source.r, source.g, source.b, as}, mode);
    const float ab = backdrop.a;
    StraightPixel out;
    // (1-as')*Cb*ab + (1-ab)*Cs*as' + B*as'*ab, premultiplied: the middle term keeps the
    // unblended source colour where the backdrop is transparent (with no backdrop there is
    // nothing to blend against, and the source must survive untouched).
    out.r = (1.0f - as) * backdrop.r * ab + (1.0f - ab) * source.r * as + blended.r * as * ab;
    out.g = (1.0f - as) * backdrop.g * ab + (1.0f - ab) * source.g * as + blended.g * as * ab;
    out.b = (1.0f - as) * backdrop.b * ab + (1.0f - ab) * source.b * as + blended.b * as * ab;
    out.a = as + ab - as * ab;
    return out;
}

} // namespace tessera::rendering::gpu

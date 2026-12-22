// SPDX-License-Identifier: MIT
//
// The YUV-to-RGB conversion of an NV12 external texture (issue #1302) and the push-constant block
// that carries it to the `batched2d_nv12` program. The coefficients are derived from the standard's
// luma weights, so the shader holds no table.

#pragma once

#include "tessera/rendering/gpu/vertex2d.hpp"
#include "tessera/rendering/rhi/external_texture.hpp"

#include <array>
#include <cstdint>

namespace tessera::rendering::gpu {

// One row per output channel: `channel = dot(row, vec4(y, u, v, 1))` over the sampled UNORM values,
// clamped to 0..1 by the caller. The result is non-linear, in the source's transfer function and
// primaries.
struct YuvToRgb {
    std::array<float, 4> red{};
    std::array<float, 4> green{};
    std::array<float, 4> blue{};
};

[[nodiscard]] constexpr YuvToRgb
yuv_to_rgb(rhi::YuvColorInfo info,
           rhi::ExternalTextureFormat format = rhi::ExternalTextureFormat::Nv12) noexcept {
    double kr = 0.2126; // BT.709
    double kb = 0.0722;
    if (info.matrix == rhi::YuvMatrix::Bt601) {
        kr = 0.299;
        kb = 0.114;
    } else if (info.matrix == rhi::YuvMatrix::Bt2020) {
        kr = 0.2627;
        kb = 0.0593;
    }
    const double kg = 1.0 - kr - kb;
    // 8-bit code ranges: limited is 16..235 luma and 16..240 chroma; full uses every code. Chroma
    // is centred on code 128 in both. 10 bits have four times those codes, but 1023 as the full
    // range, and P010 holds a code 64 times over in a 16-bit sample.
    const bool deep = format == rhi::ExternalTextureFormat::P010;
    const double unit = deep ? 65535.0 / 64.0 : 255.0; // codes in a sampled 1.0
    const double depth = deep ? 4.0 : 1.0;
    const double full = deep ? 1023.0 : 255.0;
    const bool limited = info.range == rhi::YuvRange::Limited;
    const double luma = unit / (limited ? 219.0 * depth : full);
    const double luma_offset = limited ? -16.0 / 219.0 : 0.0;
    const double chroma = unit / (limited ? 224.0 * depth : full);
    const double red_v = 2.0 * (1.0 - kr) * chroma;
    const double blue_u = 2.0 * (1.0 - kb) * chroma;
    const double green_u = -2.0 * kb * (1.0 - kb) / kg * chroma;
    const double green_v = -2.0 * kr * (1.0 - kr) / kg * chroma;
    const double centre = 128.0 * depth / unit;
    const auto row = [&](double u, double v) {
        return std::array<float, 4>{static_cast<float>(luma), static_cast<float>(u),
                                    static_cast<float>(v),
                                    static_cast<float>(luma_offset - (u + v) * centre)};
    };
    return YuvToRgb{row(0.0, red_v), row(green_u, green_v), row(blue_u, 0.0)};
}

// Whether the decoded RGB has BT.2020 primaries, with `Unspecified` resolved.
[[nodiscard]] constexpr bool has_bt2020_primaries(rhi::YuvColorInfo info) noexcept {
    if (info.primaries == rhi::YuvPrimaries::Unspecified) {
        return info.matrix == rhi::YuvMatrix::Bt2020 || info.transfer != rhi::YuvTransfer::Sdr;
    }
    return info.primaries == rhi::YuvPrimaries::Bt2020;
}

// The end points of the tone curve (external-textures.md section 7.1), for the shader.
struct ToneCurve {
    float peak = 0.0f;    // cd/m2, where the curve ends
    float peak_pq = 0.0f; // PQ(peak)
    float max_lum = 0.0f; // PQ(SDR white) / PQ(peak)
    float knee = 0.0f;    // 1.5 * max_lum - 0.5; the curve is the identity below it
};
// For a source that peaks at `nits`; 0 is the assumed 1000 cd/m2. A source darker than SDR white
// needs no curve and gets the identity.
[[nodiscard]] ToneCurve tone_curve(float nits) noexcept;

// The `batched2d_nv12` block: the shared batched2d prefix, the uv rectangle the quad shows and the
// colour description. Samples are clamped half a texel inside that rectangle, per plane, so a
// decoder's padding rows never bleed into the picture.
struct Nv12PushConstants {
    Batched2DPushConstants base;
    YuvToRgb conversion;
    std::array<float, 4> uv_bounds{0.0f, 0.0f, 1.0f, 1.0f}; // min u, min v, max u, max v
    // Added to the chroma coordinate, in chroma texels: a sample sited on a luma sample is a
    // quarter chroma texel before the middle of its block, where the texture coordinate puts it.
    std::array<float, 2> chroma_offset{};
    float transfer = 0.0f;   // rhi::YuvTransfer
    float wide_gamut = 0.0f; // 1 converts BT.2020 primaries to BT.709
    ToneCurve tone;

    void set_color(rhi::YuvColorInfo info,
                   rhi::ExternalTextureFormat format = rhi::ExternalTextureFormat::Nv12) noexcept {
        conversion = yuv_to_rgb(info, format);
        chroma_offset = {info.siting == rhi::ChromaSiting::Center ? 0.0f : 0.25f,
                         info.siting == rhi::ChromaSiting::TopLeft ? 0.25f : 0.0f};
        transfer = static_cast<float>(info.transfer);
        wide_gamut = has_bt2020_primaries(info) ? 1.0f : 0.0f;
        // HLG is relative to its display, which the shader takes as 1000 cd/m2.
        tone = tone_curve(info.transfer == rhi::YuvTransfer::Pq ? info.peak_nits : 0.0f);
    }
};

static_assert(sizeof(Nv12PushConstants) == 112, "must match the shader's 112-byte block");

} // namespace tessera::rendering::gpu

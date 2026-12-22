// SPDX-License-Identifier: MIT
//
// What a video stream says about its colours, as the renderer wants it
// (docs/design/gpu/external-textures.md section 7.1).

#pragma once

#include "mf_api.hpp"
#include "tessera/rendering/rhi/external_texture.hpp"

#include <cstdint>

namespace tessera::platform::windows {

// The attributes of a media type; 0 is "unknown" in every one of them.
struct MfColorTags {
    std::uint32_t matrix = MFVideoTransferMatrix_Unknown;
    std::uint32_t range = MFNominalRange_Unknown;
    std::uint32_t primaries = MFVideoPrimaries_Unknown;
    std::uint32_t transfer = MFVideoTransFunc_Unknown;
    std::uint32_t siting = MFVideoChromaSubsampling_Unknown;
    // cd/m2: the brightest pixel (MaxCLL) and the display it was mastered on (ST 2086).
    std::uint32_t content_peak = 0;
    std::uint32_t mastering_peak = 0;
};

[[nodiscard]] MfColorTags color_tags(IMFMediaType& type);
// `height` decides the matrix of an untagged stream.
[[nodiscard]] rendering::rhi::YuvColorInfo color_info(const MfColorTags& tags,
                                                      std::uint32_t height) noexcept;

} // namespace tessera::platform::windows

// SPDX-License-Identifier: MIT

#include "tessera/appfw/capture_stage.hpp"

#include <algorithm>
#include <cstring>
#include <vector>

namespace tessera::appfw {

namespace {

// Mirrors a frame horizontally (media-capture-v1 section 4: a front camera previews mirrored).
[[nodiscard]] std::size_t bytes_per_pixel(std::uint32_t format) noexcept {
    switch (format) {
    case kFormatRgba8:
        return 4;
    case kFormatRgb8:
        return 3;
    case kFormatGray8:
        return 1;
    default:
        return 0;
    }
}

void mirror_rgb(std::uint8_t* pixels, int width, int height, std::size_t bpp) {
    std::vector<std::uint8_t> scratch(static_cast<std::size_t>(width) * bpp);
    for (int y = 0; y < height; ++y) {
        std::uint8_t* const row =
            pixels + static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * bpp;
        for (int x = 0; x < width; ++x) {
            std::memcpy(scratch.data() + static_cast<std::size_t>(x) * bpp,
                        row + static_cast<std::size_t>(width - 1 - x) * bpp, bpp);
        }
        std::memcpy(row, scratch.data(), scratch.size());
    }
}

} // namespace

float CpuStage::clamp_gain(float gain) noexcept {
    if (!(gain >= 0.0F)) {
        return 0.0F; // NaN or negative reads as black, never undefined behaviour
    }
    return std::min(gain, 2.0F);
}

std::expected<void, CaptureError> CpuStage::process(FrameLeaseView in, FrameLeaseView out,
                                                    float gain) {
    if (in.pixels.empty() || out.pixels.empty()) {
        return std::unexpected(CaptureError{CaptureErrorKind::InvalidArgument, "empty frame"});
    }
    const std::size_t bpp = bytes_per_pixel(in.meta.format);
    if (bpp == 0 || in.meta.width <= 0 || in.meta.height <= 0) {
        return std::unexpected(
            CaptureError{CaptureErrorKind::UnsupportedFormat, "unsupported pixel format"});
    }
    const float scaled = clamp_gain(gain);
    const std::size_t count = std::min(in.pixels.size(), out.pixels.size());
    for (std::size_t index = 0; index < count; ++index) {
        const float value = static_cast<float>(in.pixels[index]) * scaled;
        out.pixels[index] = static_cast<std::uint8_t>(std::min(value, 255.0F));
    }
    out.meta = in.meta;
    if ((in.meta.flags & kFrameMirrored) != 0) {
        // Preview of a front camera (media-capture-v1 section 4). Capture leaves the flag
        // clear, so the same frame's bytes differ only by this flip.
        const std::size_t need = static_cast<std::size_t>(in.meta.width) *
                                 static_cast<std::size_t>(in.meta.height) * bpp;
        if (out.pixels.size() >= need) {
            mirror_rgb(out.pixels.data(), in.meta.width, in.meta.height, bpp);
        }
    }
    return {};
}

} // namespace tessera::appfw

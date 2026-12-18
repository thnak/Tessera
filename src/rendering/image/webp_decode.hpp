// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/image/image_decoder.hpp"
#include "tessera/rendering/image/image_loader.hpp"

#include <cstdint>
#include <expected>
#include <span>

namespace tessera::rendering::image {

// True when `bytes` start with a RIFF container whose form type is WEBP.
[[nodiscard]] bool is_webp(std::span<const std::uint8_t> bytes) noexcept;

// Decodes a WebP (lossy, lossless or with alpha) to straight-alpha RGBA8 through libwebp. Limits
// are judged on the encoded size before any pixel is allocated. A still image is reduced inside the
// decoder (libwebp's scaler) straight into the result, so the full raster never exists; an animated
// image decodes its first frame composed on the canvas (the documented behavior), then goes through
// the box filter. A non-original target never enlarges.
[[nodiscard]] std::expected<DecodedImage, ImageError>
decode_webp_image(std::span<const std::uint8_t> bytes, const ImageLimits& limits,
                  DecodeTarget target);

// The declared pixel size and frame count of a WebP, read from the bitstream header without
// decoding pixels (the build-time limit check of docs/design/resources.md section 2.1).
struct WebpInfo {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    bool animated = false;
};
[[nodiscard]] std::expected<WebpInfo, ImageError>
probe_webp_size(std::span<const std::uint8_t> bytes);

// Decode a WebP as a frame sequence (animated format: every composed canvas in display order with
// its duration; a still WebP is a one-frame sequence). Each frame is reduced to `target` and the
// framework limits are enforced before pixels are retained. Leading per-frame durations are in
// milliseconds; `loop_count` is 0 for infinite playback.
[[nodiscard]] std::expected<FrameSequence, ImageError>
decode_webp_sequence(std::span<const std::uint8_t> bytes, const ImageLimits& limits,
                     DecodeTarget target, runtime::CancellationToken cancel);

} // namespace tessera::rendering::image

// SPDX-License-Identifier: MIT

// Compatibility entry points of the original closed-enum image loader. They delegate to the open
// decoder registry's built-in provider (`image_decoder_registry.hpp`), so existing callers keep
// byte-identical behaviour while `ImageFormat` stays the baseline classification for diagnostics and
// build-time tooling.

#include "tessera/rendering/image/image_decoder_registry.hpp"
#include "tessera/rendering/image/image_loader.hpp"
#include "webp_decode.hpp"

#include <array>
#include <cstring>
#include <limits>

namespace tessera::rendering::image {
namespace {

constexpr std::array<std::uint8_t, 8> kPngSignature = {0x89, 0x50, 0x4E, 0x47,
                                                       0x0D, 0x0A, 0x1A, 0x0A};

[[nodiscard]] bool is_jpeg(std::span<const std::uint8_t> bytes) noexcept {
    return bytes.size() >= 3U && bytes[0] == 0xFFU && bytes[1] == 0xD8U && bytes[2] == 0xFFU;
}

// `probe_image_size` historically reads the header without applying limits (callers apply their
// own); use limits high enough to be a no-op while keeping the registry contract uniform.
[[nodiscard]] ImageLimits unbounded_probe_limits() noexcept {
    ImageLimits limits;
    limits.max_input_bytes = std::numeric_limits<std::size_t>::max();
    limits.max_width = std::numeric_limits<std::uint32_t>::max();
    limits.max_height = std::numeric_limits<std::uint32_t>::max();
    limits.max_pixels = std::numeric_limits<std::uint32_t>::max();
    limits.max_frames = std::numeric_limits<std::uint32_t>::max();
    limits.max_sequence_bytes = std::numeric_limits<std::size_t>::max();
    return limits;
}

} // namespace

std::string_view format_name(ImageFormat format) noexcept {
    switch (format) {
    case ImageFormat::png:
        return "png";
    case ImageFormat::jpeg:
        return "jpeg";
    case ImageFormat::webp:
        return "webp";
    case ImageFormat::unknown:
        break;
    }
    return "unknown";
}

ImageFormat detect_format(std::span<const std::uint8_t> bytes) noexcept {
    if (bytes.size() >= kPngSignature.size() &&
        std::memcmp(bytes.data(), kPngSignature.data(), kPngSignature.size()) == 0) {
        return ImageFormat::png;
    }
    if (is_jpeg(bytes)) {
        return ImageFormat::jpeg;
    }
    if (is_webp(bytes)) {
        return ImageFormat::webp;
    }
    return ImageFormat::unknown;
}

std::expected<DecodedImage, ImageError> decode_image(std::span<const std::uint8_t> bytes,
                                                     ImageLimits limits, DecodeTarget target) {
    return builtin_image_decoder_registry().decode(bytes, limits, target);
}

std::expected<ImageSizeProbe, ImageError> probe_image_size(std::span<const std::uint8_t> bytes) {
    const auto info = builtin_image_decoder_registry().probe(bytes, unbounded_probe_limits());
    if (!info.has_value()) {
        return std::unexpected(info.error());
    }
    ImageSizeProbe probe;
    probe.width = info->width;
    probe.height = info->height;
    probe.format = info->format;
    return probe;
}

} // namespace tessera::rendering::image

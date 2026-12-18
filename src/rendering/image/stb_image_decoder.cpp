// SPDX-License-Identifier: MIT

// The built-in image decoder provider: stb_image for PNG/JPEG, libjpeg-turbo's scaled IDCT for
// reduced JPEGs, and libwebp for still/animated WebP. It sits behind the open registry contract
// (`image_decoder.hpp`) so the framework can swap in platform or add-on providers without changing
// the decode path; the framework still re-checks every limit and the decoded raster.

#include "jpeg_scaled.hpp"
#include "tessera/rendering/image/image_decoder.hpp"
#include "tessera/rendering/image/image_decoder_registry.hpp"
#include "webp_decode.hpp"

#include <climits>
#include <cstdint>
#include <cstring>
#include <expected>
#include <limits>
#include <memory>
#include <utility>

#include <stb_image.h>

namespace tessera::rendering::image {
namespace {

constexpr std::uint32_t kProviderMaxDimension = 65535U;

// stb_image takes int lengths; a caller that raises `max_input_bytes` past INT_MAX cannot be served
// by this provider and gets a value instead of an overflowed cast.
[[nodiscard]] bool fits_stb_length(std::size_t size) noexcept {
    return size <= static_cast<std::size_t>(std::numeric_limits<int>::max());
}

[[nodiscard]] std::expected<ImageInfo, ImageError> probe_stb(std::span<const std::uint8_t> bytes) {
    const ImageFormat format = detect_format(bytes);
    if (format == ImageFormat::unknown) {
        return std::unexpected(ImageError::unsupported_format);
    }
    if (!fits_stb_length(bytes.size())) {
        return std::unexpected(ImageError::input_too_large);
    }
    ImageInfo info;
    info.format = format;
    if (format == ImageFormat::webp) {
        const auto webp = probe_webp_size(bytes);
        if (!webp.has_value()) {
            return std::unexpected(webp.error());
        }
        info.width = webp->width;
        info.height = webp->height;
        info.animated = webp->animated;
        info.frame_count = webp->animated ? 0U : 1U; // 0: declared count unknown at header probe
        return info;
    }
    int width = 0;
    int height = 0;
    int channels = 0;
    if (stbi_info_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height,
                              &channels) == 0 ||
        width <= 0 || height <= 0) {
        return std::unexpected(ImageError::malformed);
    }
    info.width = static_cast<std::uint32_t>(width);
    info.height = static_cast<std::uint32_t>(height);
    info.frame_count = 1U;
    return info;
}

[[nodiscard]] bool probe_within_limits(std::uint32_t width, std::uint32_t height,
                                       const ImageLimits& limits) noexcept {
    return width <= limits.max_width && height <= limits.max_height &&
           static_cast<std::uint64_t>(width) * height <= limits.max_pixels;
}

// PNG/JPEG path, copied from the previous closed-enum loader so unscaled/reduced output and the
// error values are byte-for-byte unchanged. WebP has its own libwebp path in webp_decode.cpp.
[[nodiscard]] std::expected<DecodedImage, ImageError>
decode_png_or_jpeg(std::span<const std::uint8_t> bytes, ImageFormat format, ImageLimits limits,
                   DecodeTarget target, runtime::CancellationToken cancel) {
    int encoded_width = 0;
    int encoded_height = 0;
    int encoded_channels = 0;
    // stb reads the header only; this bounds the allocation before the full decode.
    if (stbi_info_from_memory(bytes.data(), static_cast<int>(bytes.size()), &encoded_width,
                              &encoded_height, &encoded_channels) == 0 ||
        encoded_width <= 0 || encoded_height <= 0) {
        return std::unexpected(ImageError::malformed);
    }
    const auto source_width = static_cast<std::uint32_t>(encoded_width);
    const auto source_height = static_cast<std::uint32_t>(encoded_height);
    if (!probe_within_limits(source_width, source_height, limits)) {
        return std::unexpected(ImageError::limit_exceeded);
    }
    // This slice decodes 8-bit inputs only; 16-bit PNGs are rejected rather than silently narrowed.
    if (stbi_is_16_bit_from_memory(bytes.data(), static_cast<int>(bytes.size())) == 1) {
        return std::unexpected(ImageError::unsupported_format);
    }
    if (cancel.cancelled()) {
        return std::unexpected(ImageError::cancelled);
    }

    // A JPEG shown smaller than its source is decoded at 1/2, 1/4 or 1/8 inside the IDCT, so the
    // full raster is never allocated; anything that path declines falls through to stb below.
    if (format == ImageFormat::jpeg && !target.original()) {
        const ImageSize wanted = fit_decode_size(source_width, source_height, target);
        const unsigned denominator =
            jpeg_scale_denominator(source_width, source_height, wanted.width, wanted.height);
        JpegRaster scaled;
        if (denominator > 1U && decode_jpeg_scaled(bytes, denominator, scaled)) {
            DecodedImage image;
            image.width = scaled.width;
            image.height = scaled.height;
            image.source_width = source_width;
            image.source_height = source_height;
            image.format = format;
            image.rgba = std::move(scaled.rgba);
            if (image.width != wanted.width || image.height != wanted.height) {
                DecodedImage reduced = downscale_box(image, wanted.width, wanted.height);
                reduced.source_width = source_width;
                reduced.source_height = source_height;
                reduced.format = format;
                return reduced;
            }
            return image;
        }
    }

    int decoded_width = 0;
    int decoded_height = 0;
    int decoded_channels = 0;
    stbi_uc* decoded = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()),
                                             &decoded_width, &decoded_height, &decoded_channels, 4);
    if (decoded == nullptr || decoded_width <= 0 || decoded_height <= 0) {
        return std::unexpected(ImageError::malformed);
    }
    const auto decoded_w = static_cast<std::uint32_t>(decoded_width);
    const auto decoded_h = static_cast<std::uint32_t>(decoded_height);
    const std::uint64_t decoded_pixels =
        static_cast<std::uint64_t>(decoded_w) * static_cast<std::uint64_t>(decoded_h);
    if (!probe_within_limits(decoded_w, decoded_h, limits)) {
        stbi_image_free(decoded);
        return std::unexpected(ImageError::limit_exceeded);
    }

    DecodedImage image;
    image.width = decoded_w;
    image.height = decoded_h;
    image.source_width = source_width;
    image.source_height = source_height;
    image.format = format;
    const ImageSize reduced = fit_decode_size(source_width, source_height, target);
    if (reduced.width == image.width && reduced.height == image.height) {
        image.rgba.resize(static_cast<std::size_t>(decoded_pixels) * 4U);
        std::memcpy(image.rgba.data(), decoded, image.rgba.size());
        stbi_image_free(decoded);
        return image;
    }
    // Reduce straight from stb's buffer so only the small raster is ever copied into a vector.
    DecodedImage full;
    full.width = image.width;
    full.height = image.height;
    full.source_width = source_width;
    full.source_height = source_height;
    full.rgba.assign(decoded, decoded + static_cast<std::size_t>(decoded_pixels) * 4U);
    stbi_image_free(decoded);
    image = downscale_box(full, reduced.width, reduced.height);
    image.source_width = source_width;
    image.source_height = source_height;
    image.format = format;
    return image;
}

class StbImageDecoder final : public IImageDecoder {
public:
    [[nodiscard]] ImageDecoderCapabilities capabilities() const override {
        ImageDecoderCapabilities caps;
        caps.name = "stb_image";
        caps.license = "Public Domain / MIT";
        caps.signature_count = 3U;
        caps.signatures[0] = image_signature_prefix(
            std::string_view("\x89PNG\r\n\x1a\n", 8U));
        caps.signatures[1] = image_signature_prefix(std::string_view("\xFF\xD8\xFF", 3U));
        caps.signatures[2] = image_signature_riff("WEBP");
        caps.max_width = kProviderMaxDimension;
        caps.max_height = kProviderMaxDimension;
        caps.supports_animation = true; // animated WebP via libwebp demux
        caps.supports_hdr = false;
        return caps;
    }

    [[nodiscard]] std::expected<ImageInfo, ImageError>
    probe(std::span<const std::uint8_t> head) const override {
        return probe_stb(head);
    }

    [[nodiscard]] std::expected<DecodedImage, ImageError>
    decode(const ImageInput& input, const DecodeTarget& target,
           runtime::CancellationToken cancel) const override {
        if (input.bytes.empty()) {
            return std::unexpected(ImageError::invalid_argument);
        }
        if (cancel.cancelled()) {
            return std::unexpected(ImageError::cancelled);
        }
        const ImageFormat format = detect_format(input.bytes);
        if (format == ImageFormat::unknown) {
            return std::unexpected(ImageError::unsupported_format);
        }
        if (!fits_stb_length(input.bytes.size())) {
            return std::unexpected(ImageError::input_too_large);
        }
        if (format == ImageFormat::webp) {
            return decode_webp_image(input.bytes, input.limits, target);
        }
        return decode_png_or_jpeg(input.bytes, format, input.limits, target, cancel);
    }

    [[nodiscard]] std::expected<FrameSequence, ImageError>
    decode_sequence(const ImageInput& input, const DecodeTarget& target,
                    runtime::CancellationToken cancel) const override {
        if (input.bytes.empty()) {
            return std::unexpected(ImageError::invalid_argument);
        }
        if (cancel.cancelled()) {
            return std::unexpected(ImageError::cancelled);
        }
        if (detect_format(input.bytes) != ImageFormat::webp) {
            return std::unexpected(ImageError::unsupported_format);
        }
        return decode_webp_sequence(input.bytes, input.limits, target, cancel);
    }
};

} // namespace

std::unique_ptr<IImageDecoder> make_stb_image_decoder() {
    return std::make_unique<StbImageDecoder>();
}

} // namespace tessera::rendering::image

// SPDX-License-Identifier: MIT

#include "webp_decode.hpp"

#include <cstddef>
#include <cstring>
#include <memory>
#include <utility>
#include <webp/decode.h>
#include <webp/demux.h>

namespace tessera::rendering::image {
namespace {

[[nodiscard]] std::expected<DecodedImage, ImageError>
decode_first_frame(std::span<const std::uint8_t> bytes, std::uint32_t width, std::uint32_t height,
                   ImageSize wanted) {
    WebPAnimDecoderOptions options;
    if (WebPAnimDecoderOptionsInit(&options) == 0) {
        return std::unexpected(ImageError::malformed);
    }
    options.color_mode = MODE_RGBA; // straight alpha
    options.use_threads = 0;
    const WebPData data{bytes.data(), bytes.size()};
    WebPAnimDecoder* decoder = WebPAnimDecoderNew(&data, &options);
    if (decoder == nullptr) {
        return std::unexpected(ImageError::malformed);
    }
    std::uint8_t* canvas = nullptr;
    int timestamp = 0;
    const bool got = WebPAnimDecoderGetNext(decoder, &canvas, &timestamp) != 0 && canvas != nullptr;
    DecodedImage full;
    if (got) {
        full.width = width;
        full.height = height;
        full.rgba.assign(canvas, canvas + static_cast<std::size_t>(width) * height * 4U);
    }
    WebPAnimDecoderDelete(decoder);
    if (!got) {
        return std::unexpected(ImageError::malformed);
    }
    full.source_width = width;
    full.source_height = height;
    full.format = ImageFormat::webp;
    if (wanted.width == width && wanted.height == height) {
        return full;
    }
    DecodedImage reduced = downscale_box(full, wanted.width, wanted.height);
    reduced.source_width = width;
    reduced.source_height = height;
    reduced.format = ImageFormat::webp;
    return reduced;
}

} // namespace

bool is_webp(std::span<const std::uint8_t> bytes) noexcept {
    return bytes.size() >= 12U && std::memcmp(bytes.data(), "RIFF", 4) == 0 &&
           std::memcmp(bytes.data() + 8, "WEBP", 4) == 0;
}

std::expected<DecodedImage, ImageError> decode_webp_image(std::span<const std::uint8_t> bytes,
                                                          const ImageLimits& limits,
                                                          DecodeTarget target) {
    WebPBitstreamFeatures features;
    if (WebPGetFeatures(bytes.data(), bytes.size(), &features) != VP8_STATUS_OK ||
        features.width <= 0 || features.height <= 0) {
        return std::unexpected(ImageError::malformed);
    }
    const auto width = static_cast<std::uint32_t>(features.width);
    const auto height = static_cast<std::uint32_t>(features.height);
    if (width > limits.max_width || height > limits.max_height ||
        static_cast<std::uint64_t>(width) * height > limits.max_pixels) {
        return std::unexpected(ImageError::limit_exceeded);
    }
    const ImageSize wanted = fit_decode_size(width, height, target);
    if (features.has_animation != 0) {
        return decode_first_frame(bytes, width, height, wanted);
    }

    DecodedImage image;
    image.width = wanted.width;
    image.height = wanted.height;
    image.source_width = width;
    image.source_height = height;
    image.format = ImageFormat::webp;
    image.rgba.assign(static_cast<std::size_t>(wanted.width) * wanted.height * 4U, 0U);

    WebPDecoderConfig config;
    if (WebPInitDecoderConfig(&config) == 0) {
        return std::unexpected(ImageError::malformed);
    }
    config.output.colorspace = MODE_RGBA; // straight alpha
    config.output.is_external_memory = 1;
    config.output.u.RGBA.rgba = image.rgba.data();
    config.output.u.RGBA.stride = static_cast<int>(wanted.width * 4U);
    config.output.u.RGBA.size = image.rgba.size();
    config.output.width = static_cast<int>(wanted.width);
    config.output.height = static_cast<int>(wanted.height);
    if (wanted.width != width || wanted.height != height) {
        config.options.use_scaling = 1;
        config.options.scaled_width = static_cast<int>(wanted.width);
        config.options.scaled_height = static_cast<int>(wanted.height);
    }
    const VP8StatusCode status = WebPDecode(bytes.data(), bytes.size(), &config);
    WebPFreeDecBuffer(&config.output);
    if (status != VP8_STATUS_OK) {
        return std::unexpected(ImageError::malformed);
    }
    return image;
}

std::expected<WebpInfo, ImageError> probe_webp_size(std::span<const std::uint8_t> bytes) {
    WebPBitstreamFeatures features;
    if (WebPGetFeatures(bytes.data(), bytes.size(), &features) != VP8_STATUS_OK ||
        features.width <= 0 || features.height <= 0) {
        return std::unexpected(ImageError::malformed);
    }
    WebpInfo info;
    info.width = static_cast<std::uint32_t>(features.width);
    info.height = static_cast<std::uint32_t>(features.height);
    info.animated = features.has_animation != 0;
    return info;
}

namespace {

struct AnimDecoderDeleter {
    void operator()(WebPAnimDecoder* decoder) const noexcept {
        WebPAnimDecoderDelete(decoder);
    }
};

struct FrameIteratorGuard {
    WebPIterator iterator{};
    bool active = false;

    ~FrameIteratorGuard() {
        if (active) {
            WebPDemuxReleaseIterator(&iterator);
        }
    }
};

[[nodiscard]] std::uint32_t iterator_duration_ms(const FrameIteratorGuard& guard) noexcept {
    if (!guard.active || guard.iterator.duration <= 0) {
        return 0U;
    }
    return static_cast<std::uint32_t>(guard.iterator.duration);
}

} // namespace

std::expected<FrameSequence, ImageError> decode_webp_sequence(std::span<const std::uint8_t> bytes,
                                                              const ImageLimits& limits,
                                                              DecodeTarget target,
                                                              runtime::CancellationToken cancel) {
    WebPBitstreamFeatures features;
    if (WebPGetFeatures(bytes.data(), bytes.size(), &features) != VP8_STATUS_OK ||
        features.width <= 0 || features.height <= 0) {
        return std::unexpected(ImageError::malformed);
    }
    const auto width = static_cast<std::uint32_t>(features.width);
    const auto height = static_cast<std::uint32_t>(features.height);
    if (width > limits.max_width || height > limits.max_height ||
        static_cast<std::uint64_t>(width) * height > limits.max_pixels) {
        return std::unexpected(ImageError::limit_exceeded);
    }
    if (cancel.cancelled()) {
        return std::unexpected(ImageError::cancelled);
    }
    if (features.has_animation == 0) {
        auto still = decode_webp_image(bytes, limits, target);
        if (!still.has_value()) {
            return std::unexpected(still.error());
        }
        FrameSequence sequence;
        sequence.width = still->source_width;
        sequence.height = still->source_height;
        sequence.format = ImageFormat::webp;
        sequence.loop_count = 1U;
        sequence.frames.push_back(ImageFrame{std::move(*still), 0U});
        return sequence;
    }

    WebPAnimDecoderOptions options;
    if (WebPAnimDecoderOptionsInit(&options) == 0) {
        return std::unexpected(ImageError::malformed);
    }
    options.color_mode = MODE_RGBA; // straight alpha
    options.use_threads = 0;        // deterministic and bounded
    const WebPData data{bytes.data(), bytes.size()};
    const std::unique_ptr<WebPAnimDecoder, AnimDecoderDeleter> decoder(
        WebPAnimDecoderNew(&data, &options));
    if (!decoder) {
        return std::unexpected(ImageError::malformed);
    }
    WebPAnimInfo info{};
    if (WebPAnimDecoderGetInfo(decoder.get(), &info) == 0 || info.frame_count == 0U ||
        info.canvas_width == 0U || info.canvas_height == 0U) {
        return std::unexpected(ImageError::malformed);
    }
    if (info.frame_count > limits.max_frames) {
        return std::unexpected(ImageError::limit_exceeded);
    }
    const auto canvas_width = static_cast<std::uint32_t>(info.canvas_width);
    const auto canvas_height = static_cast<std::uint32_t>(info.canvas_height);
    if (canvas_width > limits.max_width || canvas_height > limits.max_height ||
        static_cast<std::uint64_t>(canvas_width) * canvas_height > limits.max_pixels) {
        return std::unexpected(ImageError::limit_exceeded);
    }
    const ImageSize wanted = fit_decode_size(canvas_width, canvas_height, target);

    FrameIteratorGuard iterator;
    const WebPDemuxer* demuxer = WebPAnimDecoderGetDemuxer(decoder.get());
    if (demuxer != nullptr && WebPDemuxGetFrame(demuxer, 1, &iterator.iterator) != 0) {
        iterator.active = true;
    }

    FrameSequence sequence;
    sequence.width = canvas_width;
    sequence.height = canvas_height;
    sequence.format = ImageFormat::webp;
    sequence.loop_count = info.loop_count;
    sequence.frames.reserve(info.frame_count);

    std::uint64_t total_bytes = 0;
    for (std::uint32_t index = 0; index < info.frame_count; ++index) {
        if (cancel.cancelled()) {
            return std::unexpected(ImageError::cancelled);
        }
        if (WebPAnimDecoderHasMoreFrames(decoder.get()) == 0) {
            return std::unexpected(ImageError::malformed);
        }
        std::uint8_t* canvas = nullptr;
        int timestamp = 0;
        if (WebPAnimDecoderGetNext(decoder.get(), &canvas, &timestamp) == 0 || canvas == nullptr) {
            return std::unexpected(ImageError::malformed);
        }
        DecodedImage full;
        full.width = canvas_width;
        full.height = canvas_height;
        full.source_width = canvas_width;
        full.source_height = canvas_height;
        full.format = ImageFormat::webp;
        full.rgba.assign(canvas,
                         canvas + static_cast<std::size_t>(canvas_width) * canvas_height * 4U);
        DecodedImage frame_image;
        if (wanted.width == canvas_width && wanted.height == canvas_height) {
            frame_image = std::move(full);
        } else {
            frame_image = downscale_box(full, wanted.width, wanted.height);
            frame_image.source_width = canvas_width;
            frame_image.source_height = canvas_height;
            frame_image.format = ImageFormat::webp;
        }
        total_bytes += frame_image.rgba.size();
        if (total_bytes > limits.max_sequence_bytes) {
            return std::unexpected(ImageError::limit_exceeded);
        }
        sequence.frames.push_back(
            ImageFrame{std::move(frame_image), iterator_duration_ms(iterator)});
        if (iterator.active && WebPDemuxNextFrame(&iterator.iterator) == 0) {
            WebPDemuxReleaseIterator(&iterator.iterator);
            iterator.active = false;
        }
    }
    if (sequence.frames.empty()) {
        return std::unexpected(ImageError::malformed);
    }
    return sequence;
}

} // namespace tessera::rendering::image

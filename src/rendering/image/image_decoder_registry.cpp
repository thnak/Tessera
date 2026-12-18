// SPDX-License-Identifier: MIT

#include "icc_profile.hpp"
#include "image_metadata_internal.hpp"
#include "tessera/rendering/image/image_decoder_registry.hpp"
#include "tessera/rendering/image/image_metadata.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <utility>

namespace tessera::rendering::image {
namespace {

[[nodiscard]] bool valid_limits(const ImageLimits& limits) noexcept {
    return limits.max_input_bytes != 0U && limits.max_width != 0U && limits.max_height != 0U &&
           limits.max_pixels != 0U && limits.max_frames != 0U && limits.max_sequence_bytes != 0U;
}

// Two claims overlap when some encoded input can satisfy both prefixes (every byte both constrain
// is compatible). A provider cannot shadow an existing claim; registration is then deterministic.
[[nodiscard]] bool signatures_overlap(const ImageSignature& left,
                                      const ImageSignature& right) noexcept {
    const std::size_t common = std::min<std::size_t>(left.length, right.length);
    for (std::size_t index = 0; index < common; ++index) {
        const std::uint8_t both = static_cast<std::uint8_t>(left.mask[index] & right.mask[index]);
        if (((left.value[index] ^ right.value[index]) & both) != 0U) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool declared_within(const ImageInfo& info, const ImageLimits& limits) noexcept {
    if (info.width == 0U || info.height == 0U) {
        return false;
    }
    if (info.width > limits.max_width || info.height > limits.max_height) {
        return false;
    }
    const std::uint64_t pixels =
        static_cast<std::uint64_t>(info.width) * static_cast<std::uint64_t>(info.height);
    if (pixels > limits.max_pixels) {
        return false;
    }
    return info.frame_count <= limits.max_frames;
}

[[nodiscard]] bool raster_dimensions_within(std::uint32_t width, std::uint32_t height,
                                            const ImageLimits& limits) noexcept {
    if (width == 0U || height == 0U || width > limits.max_width || height > limits.max_height) {
        return false;
    }
    const std::uint64_t pixels =
        static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height);
    return pixels <= limits.max_pixels;
}

// The framework's post-provider validation: a provider output must be a complete RGBA8 buffer for
// the declared dimensions, no larger than the declared source, and inside `ImageLimits`. The
// source dimensions must match the probe (a provider cannot shrink its declared source to slip a
// larger raster past layout or limits); orientation rotation happens after this check.
[[nodiscard]] std::expected<void, ImageError>
validate_decoded(DecodedImage& image, const ImageInfo& declared, const ImageLimits& limits) {
    if (image.width == 0U || image.height == 0U || image.source_width == 0U ||
        image.source_height == 0U) {
        return std::unexpected(ImageError::malformed);
    }
    // Limits are applied to the decoded raster again, independently of what the provider applied
    // (or ignored): over-limit output is always `limit_exceeded`, whichever dimension lied first.
    if (image.source_width > limits.max_width || image.source_height > limits.max_height ||
        !raster_dimensions_within(image.width, image.height, limits)) {
        return std::unexpected(ImageError::limit_exceeded);
    }
    const std::uint64_t source_pixels = static_cast<std::uint64_t>(image.source_width) *
                                        static_cast<std::uint64_t>(image.source_height);
    if (source_pixels > limits.max_pixels) {
        return std::unexpected(ImageError::limit_exceeded);
    }
    if (image.source_width != declared.width || image.source_height != declared.height) {
        return std::unexpected(ImageError::malformed);
    }
    if (image.width > image.source_width || image.height > image.source_height) {
        return std::unexpected(ImageError::malformed);
    }
    const std::uint64_t expected =
        static_cast<std::uint64_t>(image.width) * static_cast<std::uint64_t>(image.height) * 4U;
    if (image.rgba.size() != expected) {
        return std::unexpected(ImageError::malformed);
    }
    if (image.format == ImageFormat::unknown) {
        image.format = declared.format;
    }
    return {};
}

[[nodiscard]] std::expected<ImageInfo, ImageError> safe_probe(const IImageDecoder& decoder,
                                                              std::span<const std::uint8_t> bytes) {
    try {
        return decoder.probe(bytes);
    } catch (...) {
        return std::unexpected(ImageError::malformed);
    }
}

[[nodiscard]] std::expected<DecodedImage, ImageError>
safe_decode(const IImageDecoder& decoder, const ImageInput& input, const DecodeTarget& target,
            runtime::CancellationToken cancel) {
    try {
        return decoder.decode(input, target, cancel);
    } catch (...) {
        return std::unexpected(ImageError::malformed);
    }
}

[[nodiscard]] std::expected<FrameSequence, ImageError>
safe_decode_sequence(const IImageDecoder& decoder, const ImageInput& input,
                     const DecodeTarget& target, runtime::CancellationToken cancel) {
    try {
        return decoder.decode_sequence(input, target, cancel);
    } catch (...) {
        return std::unexpected(ImageError::malformed);
    }
}

// Shared front half of probe/decode/decode_sequence: input cap, provider selection, probe call and
// declared-dimension limits. The caller has already validated limits and non-empty input.
struct Probed {
    const IImageDecoder* decoder = nullptr;
    ImageInfo info;
};

[[nodiscard]] std::expected<Probed, ImageError> probe_selected(const IImageDecoder* decoder,
                                                               std::span<const std::uint8_t> bytes,
                                                               const ImageLimits& limits) {
    if (decoder == nullptr) {
        return std::unexpected(ImageError::unsupported_format);
    }
    const auto probe = safe_probe(*decoder, bytes);
    if (!probe.has_value()) {
        return std::unexpected(probe.error());
    }
    if (probe->width == 0U || probe->height == 0U) {
        return std::unexpected(ImageError::malformed);
    }
    if (!declared_within(*probe, limits)) {
        return std::unexpected(ImageError::limit_exceeded);
    }
    const ImageDecoderCapabilities caps = decoder->capabilities();
    if ((caps.max_width != 0U && probe->width > caps.max_width) ||
        (caps.max_height != 0U && probe->height > caps.max_height)) {
        return std::unexpected(ImageError::limit_exceeded);
    }
    return Probed{decoder, *probe};
}

[[nodiscard]] std::optional<detail::IccProfile>
prepare_icc(const detail::ContainerMetadata& container) {
    if (!container.icc_present || container.icc_failed || container.icc.empty()) {
        return std::nullopt;
    }
    auto parsed = detail::IccProfile::parse(container.icc);
    if (!parsed.has_value()) {
        // A malformed or unsupported (for example CMYK/LUT) ICC profile is metadata, not pixels:
        // keep the authored decode so one bad profile cannot fail the image.
        return std::nullopt;
    }
    return std::move(*parsed);
}

[[nodiscard]] std::expected<void, ImageError> check_staged_limits(const DecodedImage& image,
                                                                  const ImageLimits& limits) {
    if (image.width == 0U || image.height == 0U || image.source_width == 0U ||
        image.source_height == 0U) {
        return std::unexpected(ImageError::malformed);
    }
    if (image.width > limits.max_width || image.height > limits.max_height ||
        image.source_width > limits.max_width || image.source_height > limits.max_height) {
        return std::unexpected(ImageError::limit_exceeded);
    }
    const std::uint64_t raster_pixels = static_cast<std::uint64_t>(image.width) * image.height;
    const std::uint64_t source_pixels =
        static_cast<std::uint64_t>(image.source_width) * image.source_height;
    if (raster_pixels > limits.max_pixels || source_pixels > limits.max_pixels) {
        return std::unexpected(ImageError::limit_exceeded);
    }
    if (image.width > image.source_width || image.height > image.source_height) {
        return std::unexpected(ImageError::malformed);
    }
    const std::uint64_t expected = raster_pixels * 4U;
    if (image.rgba.size() != expected) {
        return std::unexpected(ImageError::malformed);
    }
    return {};
}

[[nodiscard]] std::expected<void, ImageError>
apply_metadata_stages(DecodedImage& image, const ImageMetadata& metadata,
                      const std::optional<detail::IccProfile>& icc, const ImageLimits& limits) {
    if (metadata.orientation != ImageOrientation::identity) {
        image = apply_orientation(image, metadata.orientation);
    }
    const auto staged = check_staged_limits(image, limits);
    if (!staged.has_value()) {
        return std::unexpected(staged.error());
    }
    if (icc.has_value()) {
        const auto applied = icc->apply(image);
        if (!applied.has_value()) {
            return std::unexpected(applied.error());
        }
    }
    return {};
}

[[nodiscard]] DecodeTarget provider_target(DecodeTarget target,
                                           const ImageMetadata& metadata) noexcept {
    if (!target.original() && orientation_swaps_axes(metadata.orientation)) {
        std::swap(target.width, target.height);
    }
    return target;
}

} // namespace

bool ImageSignature::matches(std::span<const std::uint8_t> bytes) const noexcept {
    if (!valid() || bytes.size() < length) {
        return false;
    }
    for (std::size_t index = 0; index < length; ++index) {
        if ((bytes[index] & mask[index]) != (value[index] & mask[index])) {
            return false;
        }
    }
    return true;
}

std::expected<FrameSequence, ImageError>
IImageDecoder::decode_sequence(const ImageInput&, const DecodeTarget&,
                               runtime::CancellationToken) const {
    return std::unexpected(ImageError::unsupported_format);
}

ImageDecoderRegistry::ImageDecoderRegistry(bool register_builtin) {
    if (register_builtin) {
        (void)register_decoder(make_stb_image_decoder());
    }
}

ImageDecoderRegistry::~ImageDecoderRegistry() = default;

bool ImageDecoderRegistry::register_decoder(std::unique_ptr<IImageDecoder> decoder) {
    if (decoder == nullptr) {
        return false;
    }
    const ImageDecoderCapabilities caps = decoder->capabilities();
    if (caps.signature_count == 0U ||
        caps.signature_count > ImageDecoderCapabilities::kMaxSignatures) {
        return false;
    }
    for (std::size_t index = 0; index < caps.signature_count; ++index) {
        const ImageSignature& candidate = caps.signatures[index];
        if (!candidate.valid()) {
            return false;
        }
        for (const std::unique_ptr<IImageDecoder>& existing : decoders_) {
            const ImageDecoderCapabilities existing_caps = existing->capabilities();
            const std::size_t count = std::min<std::size_t>(
                existing_caps.signature_count, ImageDecoderCapabilities::kMaxSignatures);
            for (std::size_t other = 0; other < count; ++other) {
                if (signatures_overlap(candidate, existing_caps.signatures[other])) {
                    return false;
                }
            }
        }
        for (std::size_t other = 0; other < index; ++other) {
            if (signatures_overlap(candidate, caps.signatures[other])) {
                return false;
            }
        }
    }
    decoders_.push_back(std::move(decoder));
    return true;
}

std::size_t ImageDecoderRegistry::decoder_count() const noexcept {
    return decoders_.size();
}

const IImageDecoder*
ImageDecoderRegistry::select(std::span<const std::uint8_t> bytes) const noexcept {
    for (const std::unique_ptr<IImageDecoder>& decoder : decoders_) {
        const ImageDecoderCapabilities caps = decoder->capabilities();
        const std::size_t count =
            std::min<std::size_t>(caps.signature_count, ImageDecoderCapabilities::kMaxSignatures);
        for (std::size_t index = 0; index < count; ++index) {
            if (caps.signatures[index].matches(bytes)) {
                return decoder.get();
            }
        }
    }
    return nullptr;
}

const IImageDecoder*
ImageDecoderRegistry::find_decoder(std::span<const std::uint8_t> bytes) const noexcept {
    return select(bytes);
}

ImageRegistryCapabilities ImageDecoderRegistry::capabilities() const noexcept {
    ImageRegistryCapabilities report;
    report.decoders = decoders_.size();
    const std::array<std::uint8_t, 16> png_sample{0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
    const std::array<std::uint8_t, 16> jpeg_sample{0xFF, 0xD8, 0xFF};
    std::array<std::uint8_t, 16> webp_sample{};
    webp_sample[0] = 'R';
    webp_sample[1] = 'I';
    webp_sample[2] = 'F';
    webp_sample[3] = 'F';
    webp_sample[8] = 'W';
    webp_sample[9] = 'E';
    webp_sample[10] = 'B';
    webp_sample[11] = 'P';
    report.png = select(png_sample) != nullptr;
    report.jpeg = select(jpeg_sample) != nullptr;
    report.webp = select(webp_sample) != nullptr;
    for (const std::unique_ptr<IImageDecoder>& decoder : decoders_) {
        const ImageDecoderCapabilities caps = decoder->capabilities();
        report.animated = report.animated || caps.supports_animation;
        report.hdr = report.hdr || caps.supports_hdr;
    }
    return report;
}

std::expected<ImageInfo, ImageError>
ImageDecoderRegistry::probe(std::span<const std::uint8_t> bytes, ImageLimits limits) const {
    if (bytes.empty() || !valid_limits(limits)) {
        return std::unexpected(ImageError::invalid_argument);
    }
    if (bytes.size() > limits.max_input_bytes) {
        return std::unexpected(ImageError::input_too_large);
    }
    const auto probed = probe_selected(select(bytes), bytes, limits);
    if (!probed.has_value()) {
        return std::unexpected(probed.error());
    }
    ImageInfo info = probed->info;
    info.metadata = read_image_metadata(bytes);
    return info;
}

std::expected<DecodedImage, ImageError>
ImageDecoderRegistry::decode(std::span<const std::uint8_t> bytes, ImageLimits limits,
                             DecodeTarget target, runtime::CancellationToken cancel) const {
    if (bytes.empty() || !valid_limits(limits)) {
        return std::unexpected(ImageError::invalid_argument);
    }
    if (bytes.size() > limits.max_input_bytes) {
        return std::unexpected(ImageError::input_too_large);
    }
    if (cancel.cancelled()) {
        return std::unexpected(ImageError::cancelled);
    }
    const auto probed = probe_selected(select(bytes), bytes, limits);
    if (!probed.has_value()) {
        return std::unexpected(probed.error());
    }
    if (cancel.cancelled()) {
        return std::unexpected(ImageError::cancelled);
    }
    const detail::ContainerMetadata container = detail::parse_image_container(bytes);
    const std::optional<detail::IccProfile> icc = prepare_icc(container);
    ImageInput input{bytes, limits};
    auto decoded =
        safe_decode(*probed->decoder, input, provider_target(target, container.metadata), cancel);
    if (!decoded.has_value()) {
        return std::unexpected(decoded.error());
    }
    if (cancel.cancelled()) {
        return std::unexpected(ImageError::cancelled);
    }
    const auto valid = validate_decoded(*decoded, probed->info, limits);
    if (!valid.has_value()) {
        return std::unexpected(valid.error());
    }
    const auto staged = apply_metadata_stages(*decoded, container.metadata, icc, limits);
    if (!staged.has_value()) {
        return std::unexpected(staged.error());
    }
    return decoded;
}

std::expected<FrameSequence, ImageError>
ImageDecoderRegistry::decode_sequence(std::span<const std::uint8_t> bytes, ImageLimits limits,
                                      DecodeTarget target,
                                      runtime::CancellationToken cancel) const {
    if (bytes.empty() || !valid_limits(limits)) {
        return std::unexpected(ImageError::invalid_argument);
    }
    if (bytes.size() > limits.max_input_bytes) {
        return std::unexpected(ImageError::input_too_large);
    }
    if (cancel.cancelled()) {
        return std::unexpected(ImageError::cancelled);
    }
    const auto probed = probe_selected(select(bytes), bytes, limits);
    if (!probed.has_value()) {
        return std::unexpected(probed.error());
    }
    if (cancel.cancelled()) {
        return std::unexpected(ImageError::cancelled);
    }
    const detail::ContainerMetadata container = detail::parse_image_container(bytes);
    const std::optional<detail::IccProfile> icc = prepare_icc(container);
    ImageInput input{bytes, limits};
    auto sequence = safe_decode_sequence(*probed->decoder, input,
                                         provider_target(target, container.metadata), cancel);
    if (!sequence.has_value()) {
        return std::unexpected(sequence.error());
    }
    if (cancel.cancelled()) {
        return std::unexpected(ImageError::cancelled);
    }
    if (sequence->frames.empty()) {
        return std::unexpected(ImageError::malformed);
    }
    if (sequence->frames.size() > limits.max_frames) {
        return std::unexpected(ImageError::limit_exceeded);
    }
    std::uint64_t total_bytes = 0;
    for (ImageFrame& frame : sequence->frames) {
        const auto valid = validate_decoded(frame.image, probed->info, limits);
        if (!valid.has_value()) {
            return std::unexpected(valid.error());
        }
        total_bytes += frame.image.rgba.size();
        if (total_bytes > limits.max_sequence_bytes) {
            return std::unexpected(ImageError::limit_exceeded);
        }
        frame.image.format = probed->info.format;
    }
    if (sequence->width == 0U || sequence->height == 0U) {
        sequence->width = sequence->frames.front().image.source_width;
        sequence->height = sequence->frames.front().image.source_height;
    } else if (sequence->width != sequence->frames.front().image.source_width ||
               sequence->height != sequence->frames.front().image.source_height) {
        return std::unexpected(ImageError::malformed);
    }
    for (ImageFrame& frame : sequence->frames) {
        const auto staged = apply_metadata_stages(frame.image, container.metadata, icc, limits);
        if (!staged.has_value()) {
            return std::unexpected(staged.error());
        }
        if (frame.image.source_width != sequence->frames.front().image.source_width ||
            frame.image.source_height != sequence->frames.front().image.source_height) {
            return std::unexpected(ImageError::malformed);
        }
    }
    sequence->width = sequence->frames.front().image.source_width;
    sequence->height = sequence->frames.front().image.source_height;
    sequence->format = probed->info.format;
    return sequence;
}

const ImageDecoderRegistry& builtin_image_decoder_registry() noexcept {
    static const ImageDecoderRegistry registry(true);
    return registry;
}

} // namespace tessera::rendering::image

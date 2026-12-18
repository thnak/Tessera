// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/image/image_decoder.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <vector>

namespace tessera::rendering::image {

// Snapshot of what the registered providers can decode. This is the runtime counterpart of the
// build-time per-target table (`tessera/compiler/image_capabilities.hpp`, #1359): the baseline
// rows of that table are checked against `ImageDecoderRegistry::capabilities()` in the tests so
// the two cannot drift, and a build-time report can query a registry instead of hard-coding.
struct ImageRegistryCapabilities {
    bool png = false;
    bool jpeg = false;
    bool webp = false;
    bool animated = false;
    bool hdr = false;
    std::size_t decoders = 0;

    [[nodiscard]] bool operator==(const ImageRegistryCapabilities&) const noexcept = default;
};

// Owns the image decoder providers registered in this build and is the single framework boundary
// that enforces limits, cancellation and the pixel-changing metadata stages.
//
// Contract:
// - The built-in stb_image/libwebp/libjpeg-turbo provider is registered first by default.
// - Providers claim inputs by signature; a later provider with a signature overlapping an existing
//   claim is rejected, so selection is deterministic (first matching registration).
// - `probe()` validates the input cap, selects a provider, calls its header-only `probe()`, and
//   applies `ImageLimits` to the declared dimensions (and the declared frame count when reported).
// - `decode()` calls `probe()` first, then the provider, then re-applies `ImageLimits` to the
//   decoded raster and checks the provider's output is internally consistent. A provider that
//   lies about dimensions, returns a short/oversized buffer, or ignores limits is stopped here;
//   that guarantee holds for any provider, including a fake one.
// - `decode_sequence()` applies the same checks per frame plus `max_frames` and
//   `max_sequence_bytes`; a zero frame count is never returned.
// - Any exception escaping a provider boundary becomes `ImageError::malformed`; no provider
//   exception crosses the seam.
class ImageDecoderRegistry {
public:
    explicit ImageDecoderRegistry(bool register_builtin = true);
    ~ImageDecoderRegistry();

    ImageDecoderRegistry(const ImageDecoderRegistry&) = delete;
    ImageDecoderRegistry& operator=(const ImageDecoderRegistry&) = delete;
    ImageDecoderRegistry(ImageDecoderRegistry&&) = delete;
    ImageDecoderRegistry& operator=(ImageDecoderRegistry&&) = delete;

    // Takes ownership. Returns false (and leaves the registry unchanged) for a null provider,
    // invalid capabilities (zero or malformed signatures, duplicate signature claim), or more than
    // `ImageDecoderCapabilities::kMaxSignatures` claims.
    [[nodiscard]] bool register_decoder(std::unique_ptr<IImageDecoder> decoder);

    [[nodiscard]] std::size_t decoder_count() const noexcept;
    [[nodiscard]] ImageRegistryCapabilities capabilities() const noexcept;

    // First provider whose signature matches, or null.
    [[nodiscard]] const IImageDecoder*
    find_decoder(std::span<const std::uint8_t> bytes) const noexcept;

    // Probe with the standard limits (defaulted). `probe_image_size()` uses unbounded limits to
    // keep its "header read only" behaviour; callers that need limits pass them here.
    [[nodiscard]] std::expected<ImageInfo, ImageError> probe(std::span<const std::uint8_t> bytes,
                                                             ImageLimits limits = {}) const;

    [[nodiscard]] std::expected<DecodedImage, ImageError>
    decode(std::span<const std::uint8_t> bytes, ImageLimits limits = {}, DecodeTarget target = {},
           runtime::CancellationToken cancel = {}) const;

    [[nodiscard]] std::expected<FrameSequence, ImageError>
    decode_sequence(std::span<const std::uint8_t> bytes, ImageLimits limits = {},
                    DecodeTarget target = {}, runtime::CancellationToken cancel = {}) const;

private:
    [[nodiscard]] const IImageDecoder* select(std::span<const std::uint8_t> bytes) const noexcept;

    std::vector<std::unique_ptr<IImageDecoder>> decoders_;
};

// The framework's process-wide registry containing only the built-in provider. Existing entry
// points (`decode_image`, `probe_image_size`, the decode cache) delegate here.
[[nodiscard]] const ImageDecoderRegistry& builtin_image_decoder_registry() noexcept;

} // namespace tessera::rendering::image

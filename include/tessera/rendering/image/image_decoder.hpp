// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/image/image_loader.hpp"
#include "tessera/rendering/image/image_metadata.hpp"
#include "tessera/rendering/image/image_resize.hpp"
#include "tessera/runtime/async.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

// Open image decoder contract (ADR-138 section 8, issue #1791).
//
// A decoder provider claims encoded inputs by signature, never by a declared Content-Type, and
// returns straight-alpha RGBA8 pixels. The framework owns provider selection, the `ImageLimits`
// checks (declared size after `probe()` and the decoded raster again after `decode()`), metadata
// stages and the animation scheduler; a provider is never trusted to enforce limits. No AVIF,
// HEIC or JXL decoder is bundled: those arrive as platform providers or ADR-082 add-ons, and a
// provider's licence string is informational only.
namespace tessera::rendering::image {

// One masked byte-signature claim. `mask[i]` selects which bits of `value[i]` must match the
// encoded input's first `length` bytes (0xFF = exact, 0x00 = any). A signature is at most 16 bytes
// long, which covers PNG, JPEG, WebP, GIF, AVIF and JPEG XL magic.
struct ImageSignature {
    static constexpr std::size_t kMaxBytes = 16;

    std::array<std::uint8_t, kMaxBytes> value{};
    std::array<std::uint8_t, kMaxBytes> mask{};
    std::uint8_t length = 0;

    [[nodiscard]] bool valid() const noexcept {
        return length > 0 && length <= kMaxBytes;
    }

    [[nodiscard]] bool matches(std::span<const std::uint8_t> bytes) const noexcept;
    [[nodiscard]] bool operator==(const ImageSignature&) const noexcept = default;
};

// Builds a signature from a byte pattern and a same-length mask; pattern bytes with mask 0 are
// don't-care (for example the RIFF size field in a WebP header).
[[nodiscard]] constexpr ImageSignature make_image_signature(std::string_view pattern,
                                                            std::string_view mask) noexcept {
    ImageSignature signature;
    const std::size_t length = pattern.size() < mask.size() ? pattern.size() : mask.size();
    const std::size_t count =
        length < ImageSignature::kMaxBytes ? length : ImageSignature::kMaxBytes;
    for (std::size_t index = 0; index < count; ++index) {
        signature.value[index] = static_cast<std::uint8_t>(pattern[index]);
        signature.mask[index] = static_cast<std::uint8_t>(mask[index]);
        signature.length = static_cast<std::uint8_t>(index + 1);
    }
    return signature;
}

// An exact prefix signature (`mask` is all 0xFF).
[[nodiscard]] constexpr ImageSignature image_signature_prefix(std::string_view prefix) noexcept {
    const std::size_t count =
        prefix.size() < ImageSignature::kMaxBytes ? prefix.size() : ImageSignature::kMaxBytes;
    ImageSignature signature;
    for (std::size_t index = 0; index < count; ++index) {
        signature.value[index] = static_cast<std::uint8_t>(prefix[index]);
        signature.mask[index] = 0xFFU;
        signature.length = static_cast<std::uint8_t>(index + 1);
    }
    return signature;
}

// A RIFF container claim: four-letter 'RIFF', four don't-care size bytes, then the form type.
[[nodiscard]] constexpr ImageSignature image_signature_riff(std::string_view form) noexcept {
    constexpr std::string_view kPattern = "RIFF\0\0\0\0xxxx";
    constexpr std::string_view kMask = "\xFF\xFF\xFF\xFF\0\0\0\0\xFF\xFF\xFF\xFF";
    ImageSignature signature = make_image_signature(kPattern, kMask);
    const std::size_t form_bytes = form.size() < 4U ? form.size() : 4U;
    for (std::size_t index = 0; index < form_bytes; ++index) {
        signature.value[8U + index] = static_cast<std::uint8_t>(form[index]);
    }
    return signature;
}

// What a provider declares: its identity, licence (informational), signature claims, provider
// maximum dimensions (0 = no provider cap; framework `ImageLimits` still apply), and whether it can
// yield HDR or animated sequences. Fixed-capacity by design: no allocation on the query path.
struct ImageDecoderCapabilities {
    static constexpr std::size_t kMaxSignatures = 4;

    std::string_view name{};
    std::string_view license{};
    std::array<ImageSignature, kMaxSignatures> signatures{};
    std::uint8_t signature_count = 0;
    std::uint32_t max_width = 0;
    std::uint32_t max_height = 0;
    bool supports_animation = false;
    bool supports_hdr = false;
};

// Result of the header-only `probe()` stage. `frame_count` is 1 for a still image and the declared
// frame count for an animated one (0 when the provider cannot tell without decoding; the framework
// still caps the decoded sequence). Metadata that changes pixels is reported by
// `image_metadata.hpp`, parsed by the framework from the encoded bytes.
struct ImageInfo {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    ImageFormat format = ImageFormat::unknown;
    std::uint32_t frame_count = 1;
    bool animated = false;
    bool hdr = false;
    ImageMetadata metadata; // filled by the framework from the encoded container

    [[nodiscard]] bool operator==(const ImageInfo&) const noexcept = default;
};

// Encoded bytes plus the framework limits (passed so a built-in provider can avoid allocating a
// hostile raster early; the framework enforces them independently before and after the call).
struct ImageInput {
    std::span<const std::uint8_t> bytes;
    ImageLimits limits{};
};

// One frame of an animated sequence, already reduced to the requested `DecodeTarget` (or source
// size) and carrying its display duration. Pixels are straight-alpha RGBA8, top-down, oriented and
// colour-converted by the framework's stages after the provider returns.
struct ImageFrame {
    DecodedImage image;
    std::uint32_t duration_ms = 0;
};

// A decoded animation. `loop_count == 0` means loop forever, like WebP/GIF; a positive value is
// the number of complete plays. `width`/`height` are the oriented canvas dimensions.
struct FrameSequence {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    ImageFormat format = ImageFormat::unknown;
    std::uint32_t loop_count = 0;
    std::vector<ImageFrame> frames;
};

// A build-time image decoder provider (ADR-082 add-on or built-in). `capabilities()` is fixed and
// allocation-free; `probe()` reads only headers and returns declared dimensions; `decode()` returns
// one still image; `decode_sequence()` returns an animation where the format supports one. The
// default `decode_sequence()` is `unsupported_format`.
//
// Methods are const: providers are shared by the registry and must keep any diagnostic counters
// mutable, not per-call state. The framework is the only caller on the decode path and never
// trusts a provider to apply `ImageLimits`.
class IImageDecoder {
public:
    virtual ~IImageDecoder() = default;

    [[nodiscard]] virtual ImageDecoderCapabilities capabilities() const = 0;

    // Header-only probe. `head` is the encoded input (the provider reads only what it needs); a
    // malformed header is `malformed`, an input it does not recognise is `unsupported_format`.
    [[nodiscard]] virtual std::expected<ImageInfo, ImageError>
    probe(std::span<const std::uint8_t> head) const = 0;

    // Decode one image (an animated format's first frame) under the framework's limits and target.
    [[nodiscard]] virtual std::expected<DecodedImage, ImageError>
    decode(const ImageInput& input, const DecodeTarget& target,
           runtime::CancellationToken cancel) const = 0;

    // Decode a full frame sequence. Formats without animation keep the default, which fails with
    // `unsupported_format`; an animated format returns at least one frame.
    [[nodiscard]] virtual std::expected<FrameSequence, ImageError>
    decode_sequence(const ImageInput& input, const DecodeTarget& target,
                    runtime::CancellationToken cancel) const;
};

// The built-in PNG/JPEG/WebP provider (stb_image for PNG/JPEG, libwebp for WebP, libjpeg-turbo's
// scaled IDCT for reduced JPEGs). PNG/JPEG sequences are not supported; animated WebP is.
[[nodiscard]] std::unique_ptr<IImageDecoder> make_stb_image_decoder();

} // namespace tessera::rendering::image

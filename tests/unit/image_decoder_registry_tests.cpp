// SPDX-License-Identifier: MIT
//
// Open image decoder registry contract (issue #1791 slices 1-2): provider selection by signature,
// probe-then-limits enforced by the framework for any provider (including a fake one that lies),
// deterministic registration, and capability reporting.

#include "tessera/compiler/image_capabilities.hpp"
#include "tessera/rendering/image/image_decoder_registry.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace {

namespace image = tessera::rendering::image;
namespace runtime = tessera::runtime;

[[nodiscard]] bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "image_decoder_registry: " << message << "\n";
    }
    return condition;
}

[[nodiscard]] std::vector<std::uint8_t> fake_input(std::uint8_t fill = 0x11U) {
    return {'F', 'A', 'K', 'E', 1, 2, 3, 4, fill};
}

enum class Behavior : std::uint8_t {
    ok,
    oversized_raster,
    short_raster,
    wrong_source,
    throws,
};

class FakeDecoder final : public image::IImageDecoder {
public:
    FakeDecoder(std::uint32_t width, std::uint32_t height, Behavior behavior = Behavior::ok,
                bool animated = false, bool hdr = false)
        : width_(width),
          height_(height),
          behavior_(behavior),
          animated_(animated),
          hdr_(hdr) {}

    [[nodiscard]] image::ImageDecoderCapabilities capabilities() const override {
        image::ImageDecoderCapabilities caps;
        caps.name = "fake";
        caps.license = "MIT";
        caps.signature_count = 1U;
        caps.signatures[0] = image::image_signature_prefix("FAKE");
        caps.supports_animation = animated_;
        caps.supports_hdr = hdr_;
        return caps;
    }

    [[nodiscard]] std::expected<image::ImageInfo, image::ImageError>
    probe(std::span<const std::uint8_t>) const override {
        ++probe_calls;
        image::ImageInfo info;
        info.width = width_;
        info.height = height_;
        info.format = image::ImageFormat::unknown;
        info.animated = animated_;
        info.frame_count = animated_ ? 2U : 1U;
        info.hdr = hdr_;
        return info;
    }

    [[nodiscard]] std::expected<image::DecodedImage, image::ImageError>
    decode(const image::ImageInput&, const image::DecodeTarget&,
           runtime::CancellationToken) const override {
        ++decode_calls;
        if (behavior_ == Behavior::throws) {
            throw std::runtime_error("provider failure");
        }
        image::DecodedImage out;
        out.source_width = width_;
        out.source_height = height_;
        out.width = behavior_ == Behavior::oversized_raster ? width_ + 1U : width_;
        out.height = height_;
        if (behavior_ == Behavior::wrong_source) {
            out.source_width = width_ > 1U ? width_ - 1U : width_ + 1U;
        }
        const std::size_t pixels =
            static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height);
        out.rgba.assign(pixels * 4U, 0x7FU);
        if (behavior_ == Behavior::short_raster) {
            out.rgba.pop_back();
        }
        return out;
    }

    mutable std::uint64_t probe_calls = 0;
    mutable std::uint64_t decode_calls = 0;

private:
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
    Behavior behavior_ = Behavior::ok;
    bool animated_ = false;
    bool hdr_ = false;
};

bool default_registry_and_capabilities() {
    image::ImageDecoderRegistry registry;
    bool ok = expect(registry.decoder_count() == 1U, "built-in provider is registered by default");
    const image::ImageRegistryCapabilities caps = registry.capabilities();
    ok =
        expect(caps.png && caps.jpeg && caps.webp, "built-in capabilities include PNG/JPEG/WebP") &&
        ok;
    ok = expect(caps.animated && !caps.hdr, "capabilities report animation true and HDR false") &&
         ok;
    ok = expect(caps.decoders == 1U, "capability snapshot counts the provider") && ok;
    const std::array<std::uint8_t, 8> png = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
    ok =
        expect(registry.find_decoder(png) != nullptr, "PNG signature resolves to a provider") && ok;
    const std::vector<std::uint8_t> unknown = {'G', 'I', 'F', '8', '9', 'a'};
    ok = expect(registry.find_decoder(unknown) == nullptr,
                "an unclaimed signature has no provider") &&
         ok;

    image::ImageDecoderRegistry empty(false);
    ok = expect(empty.decoder_count() == 0U && !empty.capabilities().png,
                "an empty registry reports no decoders") &&
         ok;
    ok = expect(empty.decode(png).error() == image::ImageError::unsupported_format,
                "an unclaimed signature decodes as unsupported_format") &&
         ok;

    // Runtime capability feeds the build-time per-target table (#1359, #1791 slice 6): the live
    // registry report maps onto the compiler's V1 rows without flags drifting.
    for (const std::string_view target : {"linux", "windows"}) {
        const auto row = tessera::compiler::image_target_decoders_from_runtime(target, caps);
        const auto* table_row = tessera::compiler::find_image_target_decoders(target);
        ok = expect(table_row != nullptr && row == *table_row,
                    "runtime capabilities match the compiler's per-target row") &&
             ok;
    }
    ok = expect(
             tessera::compiler::image_target_decoders_from_runtime("windows", empty.capabilities())
                     .png == false,
             "an empty runtime registry reports no PNG decodability") &&
         ok;
    return ok;
}

bool registration_rules() {
    image::ImageDecoderRegistry registry;
    bool ok = true;
    ok = expect(!registry.register_decoder(nullptr), "a null provider is rejected") && ok;
    // Overlapping the built-in PNG claim is rejected (deterministic first-match selection).
    class PngClaim final : public image::IImageDecoder {
    public:
        [[nodiscard]] image::ImageDecoderCapabilities capabilities() const override {
            image::ImageDecoderCapabilities caps;
            caps.signature_count = 1U;
            caps.signatures[0] =
                image::image_signature_prefix(std::string_view("\x89PNG\r\n\x1a\n", 8U));
            return caps;
        }
        [[nodiscard]] std::expected<image::ImageInfo, image::ImageError>
        probe(std::span<const std::uint8_t>) const override {
            image::ImageInfo info;
            info.width = 1;
            info.height = 1;
            return info;
        }
        [[nodiscard]] std::expected<image::DecodedImage, image::ImageError>
        decode(const image::ImageInput&, const image::DecodeTarget&,
               runtime::CancellationToken) const override {
            return std::unexpected(image::ImageError::malformed);
        }
    };
    ok = expect(!registry.register_decoder(std::make_unique<PngClaim>()),
                "a duplicate signature claim is rejected") &&
         ok;
    ok = expect(registry.register_decoder(
                    std::make_unique<FakeDecoder>(2, 2, Behavior::ok, false, true)),
                "a fresh claim registers") &&
         ok;
    ok = expect(!registry.register_decoder(std::make_unique<FakeDecoder>(2, 2)),
                "a second claim on the same signature is rejected") &&
         ok;
    ok = expect(registry.decoder_count() == 2U, "rejected claims leave the count unchanged") && ok;
    ok = expect(registry.capabilities().hdr,
                "a provider's HDR flag reaches the capability report") &&
         ok;
    return ok;
}

bool probe_then_limits_for_fake_provider() {
    auto fake = std::make_unique<FakeDecoder>(16, 16);
    FakeDecoder* raw = fake.get();
    image::ImageDecoderRegistry registry;
    bool ok = expect(registry.register_decoder(std::move(fake)), "fake provider registers");
    const std::vector<std::uint8_t> bytes = fake_input();

    image::ImageLimits limits;
    limits.max_width = 8;
    ok = expect(registry.probe(bytes, limits).error() == image::ImageError::limit_exceeded,
                "probe rejects declared width over the limit") &&
         ok;
    ok = expect(registry.decode(bytes, limits).error() == image::ImageError::limit_exceeded,
                "decode rejects declared dimensions before the provider runs") &&
         ok;
    ok = expect(raw->probe_calls == 2U && raw->decode_calls == 0U,
                "decode stops after probe; provider decode was never called") &&
         ok;
    ok = expect(registry.decode(bytes).has_value(), "a within-limit fake decode succeeds") && ok;
    ok = expect(raw->decode_calls == 1U, "provider decode runs after the probe passes") && ok;

    image::ImageLimits few = {};
    few.max_pixels = 100;
    ok = expect(registry.decode(bytes, few).error() == image::ImageError::limit_exceeded,
                "the declared pixel budget is enforced") &&
         ok;
    ok = expect(raw->decode_calls == 1U, "pixel-budget rejection skips provider decode") && ok;

    image::ImageLimits narrow = {};
    narrow.max_input_bytes = 4;
    ok = expect(registry.decode(bytes, narrow).error() == image::ImageError::input_too_large,
                "the input cap fires before probe") &&
         ok;
    ok = expect(raw->probe_calls == 4U, "the provider is not called when input is too large") && ok;
    return ok;
}

bool decoded_raster_limits_and_validation() {
    const std::vector<std::uint8_t> bytes = fake_input();
    image::ImageLimits limits;
    limits.max_width = 4;
    limits.max_height = 4;
    bool ok = true;

    {
        image::ImageDecoderRegistry registry;
        (void)registry.register_decoder(
            std::make_unique<FakeDecoder>(4, 4, Behavior::oversized_raster));
        ok = expect(registry.decode(bytes, limits).error() == image::ImageError::limit_exceeded,
                    "a raster wider than the limit is rejected after decode") &&
             ok;
    }
    {
        image::ImageDecoderRegistry registry;
        (void)registry.register_decoder(
            std::make_unique<FakeDecoder>(4, 4, Behavior::short_raster));
        ok = expect(registry.decode(bytes, limits).error() == image::ImageError::malformed,
                    "a short RGBA buffer is malformed") &&
             ok;
    }
    {
        image::ImageDecoderRegistry registry;
        (void)registry.register_decoder(
            std::make_unique<FakeDecoder>(4, 4, Behavior::wrong_source));
        ok = expect(registry.decode(bytes, limits).error() == image::ImageError::malformed,
                    "source dimensions must match the probe") &&
             ok;
    }
    {
        image::ImageDecoderRegistry registry;
        (void)registry.register_decoder(std::make_unique<FakeDecoder>(4, 4, Behavior::throws));
        ok = expect(registry.decode(bytes, limits).error() == image::ImageError::malformed,
                    "a provider exception becomes malformed at the framework boundary") &&
             ok;
    }
    return ok;
}

bool cancellation() {
    image::ImageDecoderRegistry registry;
    auto fake = std::make_unique<FakeDecoder>(4, 4);
    FakeDecoder* raw = fake.get();
    (void)registry.register_decoder(std::move(fake));
    runtime::CancellationSource source;
    source.cancel();
    const std::vector<std::uint8_t> bytes = fake_input();
    const bool ok = expect(registry.decode(bytes, {}, {}, source.token()).error() ==
                               image::ImageError::cancelled,
                           "a cancelled token is rejected as cancelled");
    return expect(raw->decode_calls == 0U, "cancelled decode never calls the provider") && ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = default_registry_and_capabilities() && ok;
    ok = registration_rules() && ok;
    ok = probe_then_limits_for_fake_provider() && ok;
    ok = decoded_raster_limits_and_validation() && ok;
    ok = cancellation() && ok;
    if (!ok) {
        tessera::testing::err() << "image_decoder_registry: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "image_decoder_registry: ok\n";
    return 0;
}

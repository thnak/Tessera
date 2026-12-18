// SPDX-License-Identifier: MIT
//
// ICC -> sRGB conversion stage and the framework's post-provider orientation/ICC application
// through the open decoder registry (issue #1791 slice 3).

#include "image_metadata_test_support.hpp"

#include "tessera/rendering/image/image_decoder_registry.hpp"
#include "tessera/rendering/image/image_metadata.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <expected>
#include <memory>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace tessera::test::image_metadata;
namespace image = tessera::rendering::image;
namespace runtime = tessera::runtime;

bool icc_conversion_stage() {
    image::DecodedImage gray;
    gray.width = 1U;
    gray.height = 3U;
    gray.source_width = 1U;
    gray.source_height = 3U;
    gray.format = image::ImageFormat::jpeg;
    gray.content_hash = 0x55U;
    gray.rgba = {0, 0, 0, 255, 128, 128, 128, 128, 255, 255, 255, 0};
    const std::vector<std::uint8_t> linear_profile = make_icc(kSrgbD50Columns);
    const auto brightened = image::apply_icc_to_srgb(gray, linear_profile);
    bool ok = expect(brightened.has_value(), "linear sRGB-primaries profile converts");
    if (!brightened.has_value()) {
        return false;
    }
    ok = expect(pixel_at(*brightened, 0U, 0U)[0] == 0U &&
                    pixel_at(*brightened, 0U, 2U)[0] == 255U,
                "black and white are preserved by the colour stage") &&
         ok;
    const auto mid = pixel_at(*brightened, 0U, 1U);
    ok = expect(mid[0] >= 184U && mid[0] <= 191U && mid[1] == mid[0] && mid[2] == mid[0] &&
                    mid[3] == 128U,
                "a linear mid-gray encodes to sRGB near 188 and keeps alpha") &&
         ok;
    ok = expect(brightened->source_width == 1U && brightened->source_height == 3U &&
                    brightened->format == image::ImageFormat::jpeg &&
                    brightened->content_hash == 0x55U,
                "colour stage preserves source metadata") &&
         ok;

    image::DecodedImage ramp;
    ramp.width = 5U;
    ramp.height = 1U;
    ramp.source_width = 5U;
    ramp.source_height = 1U;
    ramp.rgba = {0, 0, 0, 255, 64, 64, 64, 255, 128, 128, 128, 255,
                 192, 192, 192, 255, 255, 255, 255, 255};
    const std::vector<std::uint8_t> srgb_profile =
        make_icc(kSrgbD50Columns, TrcMode::srgb_parametric);
    const auto roundtrip = image::apply_icc_to_srgb(ramp, srgb_profile);
    ok = expect(roundtrip.has_value(), "parametric sRGB profile converts") && ok;
    if (roundtrip.has_value()) {
        for (std::uint32_t x = 0; x < 5U; ++x) {
            const std::uint8_t original = ramp.rgba[x * 4U];
            const std::uint8_t value = pixel_at(*roundtrip, x, 0U)[0];
            const int diff = static_cast<int>(value) - static_cast<int>(original);
            ok = expect(diff >= -2 && diff <= 2,
                        "sRGB-tagged pixels round-trip through the sRGB profile") &&
                 ok;
        }
    }

    const std::vector<std::uint8_t> truncated = {1, 2, 3};
    ok = expect(image::apply_icc_to_srgb(gray, truncated).error() ==
                    image::ImageError::malformed,
                "a truncated ICC profile is malformed") &&
         ok;
    std::vector<std::uint8_t> cmyk = make_icc(kSrgbD50Columns);
    std::memcpy(cmyk.data() + 16U, "CMYK", 4U);
    ok = expect(image::apply_icc_to_srgb(gray, cmyk).error() ==
                    image::ImageError::unsupported_format,
                "a non-RGB profile is unsupported_format") &&
         ok;
    std::vector<std::uint8_t> missing = make_icc(kSrgbD50Columns);
    std::memcpy(missing.data() + 132U, "xXYZ", 4U);
    ok = expect(image::apply_icc_to_srgb(gray, missing).error() ==
                    image::ImageError::unsupported_format,
                "a profile missing matrix tags is unsupported_format") &&
         ok;
    return ok;
}

class PixelDecoder final : public image::IImageDecoder {
public:
    PixelDecoder(std::uint32_t width, std::uint32_t height, std::vector<std::uint8_t> rgba)
        : width_(width), height_(height), rgba_(std::move(rgba)) {}

    [[nodiscard]] image::ImageDecoderCapabilities capabilities() const override {
        image::ImageDecoderCapabilities caps;
        caps.name = "pixel_fake";
        caps.signature_count = 1U;
        caps.signatures[0] = image::image_signature_prefix(std::string_view("\xFF\xD8\xFF", 3U));
        return caps;
    }

    [[nodiscard]] std::expected<image::ImageInfo, image::ImageError>
    probe(std::span<const std::uint8_t>) const override {
        image::ImageInfo info;
        info.width = width_;
        info.height = height_;
        info.format = image::ImageFormat::jpeg;
        return info;
    }

    [[nodiscard]] std::expected<image::DecodedImage, image::ImageError>
    decode(const image::ImageInput&, const image::DecodeTarget& target,
           runtime::CancellationToken) const override {
        last_target_width = target.width;
        last_target_height = target.height;
        image::DecodedImage out;
        out.width = width_;
        out.height = height_;
        out.source_width = width_;
        out.source_height = height_;
        out.format = image::ImageFormat::jpeg;
        out.rgba = rgba_;
        return out;
    }

    mutable std::uint32_t last_target_width = 0;
    mutable std::uint32_t last_target_height = 0;

private:
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
    std::vector<std::uint8_t> rgba_;
};

bool framework_metadata_stages() {
    const std::vector<std::uint8_t> profile = make_icc(kSrgbD50Columns);
    const std::vector<std::uint8_t> jpeg = make_jpeg(6U, &profile);
    auto fake = std::make_unique<PixelDecoder>(
        2U, 1U, std::vector<std::uint8_t>{128, 128, 128, 255, 0, 0, 0, 128});
    PixelDecoder* raw = fake.get();
    image::ImageDecoderRegistry registry(false);
    bool ok = expect(registry.register_decoder(std::move(fake)), "fake JPEG provider registers");
    const auto info = registry.probe(jpeg);
    ok = expect(info.has_value() &&
                    info->metadata.orientation == image::ImageOrientation::rotate_90 &&
                    info->metadata.has_icc_profile,
                "probe reports container metadata alongside declared size") &&
         ok;
    const auto decoded = registry.decode(jpeg);
    ok = expect(decoded.has_value(), "framework decodes through fake provider with metadata") && ok;
    if (decoded.has_value()) {
        ok = expect(decoded->width == 1U && decoded->height == 2U && decoded->source_width == 1U &&
                        decoded->source_height == 2U,
                    "orientation swaps the framework output and source dimensions") &&
             ok;
        const auto top = pixel_at(*decoded, 0U, 0U);
        const auto bottom = pixel_at(*decoded, 0U, 1U);
        ok = expect(top[0] >= 184U && top[0] <= 191U && top[3] == 255U,
                    "top frame pixel is oriented then colour-converted") &&
             ok;
        ok = expect(bottom[0] == 0U && bottom[1] == 0U && bottom[2] == 0U && bottom[3] == 128U,
                    "bottom frame pixel keeps black and alpha") &&
             ok;
    }
    const auto targeted = registry.decode(jpeg, {}, image::DecodeTarget{100, 200});
    ok = expect(targeted.has_value() && raw->last_target_width == 200U &&
                    raw->last_target_height == 100U,
                "axis-swapping orientation swaps the decode target passed to the provider") &&
         ok;

    const std::vector<std::uint8_t> bogus_profile = {1, 2, 3};
    const std::vector<std::uint8_t> bad_icc = make_jpeg(0U, &bogus_profile);
    image::ImageDecoderRegistry bad_registry(false);
    (void)bad_registry.register_decoder(
        std::make_unique<PixelDecoder>(1U, 1U, std::vector<std::uint8_t>{7, 8, 9, 10}));
    const auto bad = bad_registry.decode(bad_icc);
    ok = expect(bad.has_value() && pixel_at(*bad, 0U, 0U) ==
                                     std::array<std::uint8_t, 4>{7, 8, 9, 10},
                "a malformed embedded ICC profile keeps the authored pixels") &&
         ok;

    const std::vector<std::uint8_t> limit_jpeg = make_jpeg(6U);
    image::ImageDecoderRegistry limit_registry(false);
    (void)limit_registry.register_decoder(std::make_unique<PixelDecoder>(
        2U, 4U, std::vector<std::uint8_t>(2U * 4U * 4U, 0U)));
    image::ImageLimits limits;
    limits.max_width = 3U;
    limits.max_height = 4U;
    ok = expect(limit_registry.decode(limit_jpeg, limits).error() ==
                    image::ImageError::limit_exceeded,
                "limits are re-applied to the oriented decoded raster") &&
         ok;
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = icc_conversion_stage() && ok;
    ok = framework_metadata_stages() && ok;
    if (!ok) {
        tessera::testing::err() << "image_metadata_icc: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "image_metadata_icc: ok\n";
    return 0;
}

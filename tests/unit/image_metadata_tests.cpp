// SPDX-License-Identifier: MIT
//
// EXIF orientation permutation and container metadata extraction (issue #1791 slice 3).

#include "image_metadata_test_support.hpp"

#include "tessera/rendering/image/image_metadata.hpp"

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace {

using namespace tessera::test::image_metadata;
namespace image = tessera::rendering::image;

bool orientation_stage() {
    image::DecodedImage input;
    input.width = 2U;
    input.height = 2U;
    input.source_width = 2U;
    input.source_height = 2U;
    input.format = image::ImageFormat::png;
    input.content_hash = 0x1234U;
    input.rgba = {10, 0, 0, 255, 20, 0, 0, 255, 30, 0, 0, 255, 40, 0, 0, 255};
    const std::array<std::array<std::uint8_t, 4>, 8> expected = {{
        {10, 20, 30, 40},
        {20, 10, 40, 30},
        {40, 30, 20, 10},
        {30, 40, 10, 20},
        {10, 30, 20, 40},
        {30, 10, 40, 20},
        {40, 20, 30, 10},
        {20, 40, 10, 30},
    }};
    bool ok = true;
    for (std::uint8_t value = 1U; value <= 8U; ++value) {
        const auto orientation = static_cast<image::ImageOrientation>(value);
        const image::DecodedImage out = image::apply_orientation(input, orientation);
        const std::array<std::uint8_t, 4> linear = {
            out.rgba[0], out.rgba[4], out.rgba[8], out.rgba[12]};
        ok = expect(out.width == 2U && out.height == 2U &&
                        out.content_hash == input.content_hash &&
                        out.format == input.format,
                    "orientation preserves size (non-swapping), format and hash") &&
             ok;
        ok = expect(linear == expected[value - 1U], "orientation pixel mapping matches EXIF") && ok;
        ok = expect(out.rgba[1] % 10U == 0U && out.rgba[3] == 255U,
                    "alpha and green channels travel with their pixel") &&
             ok;
    }
    image::DecodedImage wide = input;
    wide.width = 2U;
    wide.height = 1U;
    wide.source_width = 3U;
    wide.source_height = 2U;
    wide.rgba = {10, 0, 0, 255, 20, 0, 0, 255};
    const image::DecodedImage rotated =
        image::apply_orientation(wide, image::ImageOrientation::rotate_90);
    ok = expect(rotated.width == 1U && rotated.height == 2U && rotated.source_width == 2U &&
                    rotated.source_height == 3U,
                "axis-swapping orientation swaps both raster and source dimensions") &&
         ok;
    ok = expect(pixel_at(rotated, 0U, 0U)[0] == 10U && pixel_at(rotated, 0U, 1U)[0] == 20U,
                "rotate_90 places the left source pixel on top") &&
         ok;
    return ok;
}

bool container_metadata() {
    const std::vector<std::uint8_t> icc = make_icc(kSrgbD50Columns);
    bool ok = true;

    const std::vector<std::uint8_t> jpeg = make_jpeg(6U, &icc);
    const image::ImageMetadata jpeg_meta = image::read_image_metadata(jpeg);
    ok = expect(jpeg_meta.orientation == image::ImageOrientation::rotate_90 &&
                    jpeg_meta.has_icc_profile && !jpeg_meta.has_hdr_gain_map,
                "JPEG APP1 orientation and APP2 ICC are detected") &&
         ok;
    const auto extracted = image::extract_icc_profile(jpeg);
    ok = expect(extracted.has_value() && *extracted == icc,
                "JPEG APP2 profile is extracted") &&
         ok;

    std::vector<std::uint8_t> xmp = {0xFFU, 0xD8U};
    std::vector<std::uint8_t> payload;
    push_bytes(payload, std::string_view("http://ns.adobe.com/xap/1.0/\0", 29U));
    push_bytes(payload, "<x:xmpmeta hdrgm:Version='1.0'/>");
    append_jpeg_segment(xmp, 0xE1U, payload);
    xmp.push_back(0xFFU);
    xmp.push_back(0xD9U);
    ok = expect(image::read_image_metadata(xmp).has_hdr_gain_map,
                "JPEG XMP hdrgm marker flags a gain map") &&
         ok;

    const std::vector<std::uint8_t> png = make_png(3U, &icc);
    const image::ImageMetadata png_meta = image::read_image_metadata(png);
    ok = expect(png_meta.orientation == image::ImageOrientation::rotate_180 &&
                    png_meta.has_icc_profile,
                "PNG eXIf orientation and iCCP profile are detected") &&
         ok;
    const auto png_icc = image::extract_icc_profile(png);
    ok = expect(png_icc.has_value() && *png_icc == icc,
                "PNG iCCP profile inflates through the vendored zlib decoder") &&
         ok;

    const std::vector<std::uint8_t> webp = make_webp(8U, &icc);
    const image::ImageMetadata webp_meta = image::read_image_metadata(webp);
    ok = expect(webp_meta.orientation == image::ImageOrientation::rotate_270 &&
                    webp_meta.has_icc_profile,
                "WebP EXIF orientation and ICCP profile are detected") &&
         ok;
    const auto webp_icc = image::extract_icc_profile(webp);
    ok = expect(webp_icc.has_value() && *webp_icc == icc, "WebP ICCP profile is extracted") && ok;

    const std::vector<std::uint8_t> split = make_jpeg(0U, &icc, true);
    const auto split_icc = image::extract_icc_profile(split);
    ok = expect(split_icc.has_value() && *split_icc == icc,
                "out-of-order JPEG ICC chunks are reassembled by sequence number") &&
         ok;

    const std::vector<std::uint8_t> no_profile = make_jpeg(0U);
    ok = expect(image::extract_icc_profile(no_profile).error() ==
                    image::ImageError::unsupported_format,
                "a container without ICC reports unsupported_format") &&
         ok;
    const std::vector<std::uint8_t> truncated = {0xFFU, 0xD8U, 0xFFU, 0xE1U, 0x00U, 0x20U};
    ok = expect(image::read_image_metadata(truncated).orientation ==
                    image::ImageOrientation::identity,
                "malformed metadata falls back to default orientation") &&
         ok;
    ok = expect(image::extract_icc_profile(truncated).error() == image::ImageError::malformed,
                "a malformed container reports malformed from ICC extraction") &&
         ok;
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = orientation_stage() && ok;
    ok = container_metadata() && ok;
    if (!ok) {
        tessera::testing::err() << "image_metadata: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "image_metadata: ok\n";
    return 0;
}

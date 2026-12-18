// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/image/image_loader.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <vector>

// Pixel-changing metadata and its explicit stages (ADR-138 section 8.5, issue #1791 slice 3).
//
// The framework reads EXIF orientation, an embedded ICC colour profile and the Ultra HDR gain-map
// marker from the encoded container (JPEG APP1/APP2, PNG eXIf/iCCP, WebP EXIF/ICCP) without
// decoding pixels. EXIF orientation is a pure pixel permutation; an ICC matrix/TRC RGB profile is
// converted to sRGB through PCS XYZ (D50 -> D65 Bradford adaptation) and the sRGB transfer curve.
// An unsupported or malformed ICC profile never fails an image: the authored pixels are kept and
// the metadata flag remains visible on the probe. The HDR gain-map marker is reported but gain-map
// tone mapping is a separate deferred stage (no implicit tone mapping).
namespace tessera::rendering::image {

// EXIF orientation values 1..8. 5..8 swap the width and height axes.
enum class ImageOrientation : std::uint8_t {
    identity = 1,
    flip_horizontal = 2,
    rotate_180 = 3,
    flip_vertical = 4,
    transpose = 5,
    rotate_90 = 6,       // rotate 90 degrees clockwise
    transverse = 7,
    rotate_270 = 8,      // rotate 90 degrees counter-clockwise
};

[[nodiscard]] constexpr bool orientation_swaps_axes(ImageOrientation orientation) noexcept {
    return static_cast<std::uint8_t>(orientation) >= 5U;
}

struct ImageMetadata {
    ImageOrientation orientation = ImageOrientation::identity;
    bool has_icc_profile = false;
    bool has_hdr_gain_map = false;

    [[nodiscard]] bool operator==(const ImageMetadata&) const noexcept = default;
};

// Container scan bounded to the header/chunk tables; malformed metadata is ignored (defaults) and
// this function never throws. Recognised containers are the baseline signatures (PNG/JPEG/WebP);
// an unknown container returns default metadata.
[[nodiscard]] ImageMetadata read_image_metadata(std::span<const std::uint8_t> bytes) noexcept;

// Extracts the embedded ICC profile (JPEG APP2 concatenated chunks, PNG iCCP expanded through the
// vendored stb zlib decoder, WebP ICCP). Returns `unsupported_format` when no profile is embedded,
// `malformed` for a broken profile container/chunk or decompression failure, and `limit_exceeded`
// when the profile exceeds the fixed 4 MiB bound.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, ImageError>
extract_icc_profile(std::span<const std::uint8_t> bytes);

// Explicit orientation stage: pure pixel permutation of straight-alpha RGBA8. Swaps width/height
// and source_width/source_height for orientations 5..8; preserves format, content hash and alpha.
// An invalid buffer (not width*height*4) is returned unchanged, so callers validate first.
[[nodiscard]] DecodedImage apply_orientation(const DecodedImage& image,
                                            ImageOrientation orientation);

// Explicit colour stage: converts RGB pixels described by a matrix/TRC RGB ICC profile to sRGB
// (D65). Alpha is preserved, as are source dimensions, format and content hash. LUT/CMYK/Lab
// profiles are `unsupported_format`; a structurally broken profile is `malformed`.
[[nodiscard]] std::expected<DecodedImage, ImageError>
apply_icc_to_srgb(const DecodedImage& image, std::span<const std::uint8_t> icc_profile);

} // namespace tessera::rendering::image

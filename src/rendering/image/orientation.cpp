// SPDX-License-Identifier: MIT

#include "tessera/rendering/image/image_metadata.hpp"

#include <cstddef>
#include <cstdint>

namespace tessera::rendering::image {
namespace {

[[nodiscard]] std::uint8_t orientation_value(ImageOrientation orientation) noexcept {
    return static_cast<std::uint8_t>(orientation);
}

// Maps an output pixel back to its input pixel for each EXIF orientation. 5..8 exchange the axes,
// so the output buffer is height x width of the input.
void source_coords(ImageOrientation orientation, std::uint32_t x, std::uint32_t y,
                   std::uint32_t width, std::uint32_t height, std::uint32_t& sx,
                   std::uint32_t& sy) noexcept {
    switch (orientation) {
    case ImageOrientation::identity:
        sx = x;
        sy = y;
        return;
    case ImageOrientation::flip_horizontal:
        sx = width - 1U - x;
        sy = y;
        return;
    case ImageOrientation::rotate_180:
        sx = width - 1U - x;
        sy = height - 1U - y;
        return;
    case ImageOrientation::flip_vertical:
        sx = x;
        sy = height - 1U - y;
        return;
    case ImageOrientation::transpose:
        sx = y;
        sy = x;
        return;
    case ImageOrientation::rotate_90:
        sx = y;
        sy = height - 1U - x;
        return;
    case ImageOrientation::transverse:
        sx = width - 1U - y;
        sy = height - 1U - x;
        return;
    case ImageOrientation::rotate_270:
        sx = width - 1U - y;
        sy = x;
        return;
    }
    sx = x;
    sy = y;
}

} // namespace

DecodedImage apply_orientation(const DecodedImage& image, ImageOrientation orientation) {
    const std::uint8_t value = orientation_value(orientation);
    if (value < 1U || value > 8U) {
        return image;
    }
    if (orientation == ImageOrientation::identity) {
        return image;
    }
    const std::size_t expected = static_cast<std::size_t>(image.width) * image.height * 4U;
    if (image.width == 0U || image.height == 0U || image.rgba.size() != expected) {
        return image;
    }
    const bool swap = orientation_swaps_axes(orientation);
    DecodedImage out;
    out.width = swap ? image.height : image.width;
    out.height = swap ? image.width : image.height;
    out.source_width = swap ? image.source_height : image.source_width;
    out.source_height = swap ? image.source_width : image.source_height;
    out.format = image.format;
    out.content_hash = image.content_hash;
    out.rgba.resize(expected);
    for (std::uint32_t y = 0; y < out.height; ++y) {
        for (std::uint32_t x = 0; x < out.width; ++x) {
            std::uint32_t sx = 0;
            std::uint32_t sy = 0;
            source_coords(orientation, x, y, image.width, image.height, sx, sy);
            const std::size_t src = (static_cast<std::size_t>(sy) * image.width + sx) * 4U;
            const std::size_t dst = (static_cast<std::size_t>(y) * out.width + x) * 4U;
            for (std::size_t channel = 0; channel < 4U; ++channel) {
                out.rgba[dst + channel] = image.rgba[src + channel];
            }
        }
    }
    return out;
}

} // namespace tessera::rendering::image

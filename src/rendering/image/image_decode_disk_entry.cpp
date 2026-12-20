// SPDX-License-Identifier: MIT

#include "image_decode_disk_entry.hpp"

#include <array>
#include <cstddef>
#include <cstring>
#include <vector>

namespace tessera::rendering::image::disk_detail {
namespace {

constexpr std::array<char, 4> kMagic = {'T', 'D', 'I', '1'};
constexpr std::size_t kHeaderBytes = 56;
constexpr std::size_t kChecksumBytes = 8;
constexpr std::uint64_t kFnvOffset = 1469598103934665603ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

void append_u32(std::string& out, std::uint32_t value) {
    out.push_back(static_cast<char>(value & 0xFFU));
    out.push_back(static_cast<char>((value >> 8U) & 0xFFU));
    out.push_back(static_cast<char>((value >> 16U) & 0xFFU));
    out.push_back(static_cast<char>((value >> 24U) & 0xFFU));
}

void append_u64(std::string& out, std::uint64_t value) {
    for (int shift = 0; shift < 64; shift += 8) {
        out.push_back(static_cast<char>((value >> shift) & 0xFFU));
    }
}

[[nodiscard]] std::uint32_t read_u32(std::string_view bytes, std::size_t at) noexcept {
    return static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at])) |
           static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at + 1])) << 8U |
           static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at + 2])) << 16U |
           static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at + 3])) << 24U;
}

[[nodiscard]] std::uint64_t read_u64(std::string_view bytes, std::size_t at) noexcept {
    std::uint64_t value = 0;
    for (int index = 7; index >= 0; --index) {
        value = (value << 8U) | static_cast<std::uint64_t>(static_cast<unsigned char>(
                                    bytes[at + static_cast<std::size_t>(index)]));
    }
    return value;
}

[[nodiscard]] std::uint64_t checksum(std::string_view bytes) noexcept {
    std::uint64_t hash = kFnvOffset;
    for (const char character : bytes) {
        hash = (hash ^ static_cast<std::uint8_t>(character)) * kFnvPrime;
    }
    return hash;
}

[[nodiscard]] bool valid_target(DecodeTarget target, std::uint32_t target_width,
                                std::uint32_t target_height) noexcept {
    if (target.original()) {
        return target_width == 0 && target_height == 0;
    }
    return target_width == target.width && target_height == target.height;
}

// The raster the entry claims must fit the caller's limits; the same rules `decode_image` and
// `ImageDecodeCache::lookup` enforce. A valid checksum is not trusted to mean a valid size.
[[nodiscard]] bool within_limits(const DecodedImage& image, const ImageLimits& limits) noexcept {
    if (limits.max_input_bytes == 0 || limits.max_width == 0 || limits.max_height == 0 ||
        limits.max_pixels == 0) {
        return false;
    }
    if (image.width == 0 || image.height == 0 || image.source_width == 0 ||
        image.source_height == 0) {
        return false;
    }
    if (image.width > image.source_width || image.height > image.source_height) {
        return false;
    }
    if (image.source_width > limits.max_width || image.source_height > limits.max_height) {
        return false;
    }
    if (image.width > limits.max_width || image.height > limits.max_height) {
        return false;
    }
    const std::uint64_t source_pixels =
        static_cast<std::uint64_t>(image.source_width) * image.source_height;
    return source_pixels <= limits.max_pixels;
}

} // namespace

std::string encode_entry(const DecodedImage& image, DecodeTarget target,
                         std::uint32_t format_version) {
    const std::uint64_t stride = static_cast<std::uint64_t>(image.width) * 4ULL;
    // The writer copies exactly the bytes it holds; the reader rejects a raster that is not
    // `stride * height`, so a malformed image cannot smuggle a short or overlong payload.
    const std::uint64_t rgba_size = image.rgba.size();
    std::string out;
    out.reserve(kHeaderBytes + static_cast<std::size_t>(rgba_size) + kChecksumBytes);
    out.append(kMagic.data(), kMagic.size());
    append_u32(out, format_version);
    append_u32(out, image.width);
    append_u32(out, image.height);
    append_u32(out, image.source_width);
    append_u32(out, image.source_height);
    append_u32(out, static_cast<std::uint32_t>(image.format));
    append_u32(out, static_cast<std::uint32_t>(stride));
    append_u32(out, target.original() ? 0U : target.width);
    append_u32(out, target.original() ? 0U : target.height);
    append_u64(out, image.content_hash);
    append_u64(out, rgba_size);
    out.append(reinterpret_cast<const char*>(image.rgba.data()),
               static_cast<std::size_t>(rgba_size));
    append_u64(out, checksum(std::string_view(out)));
    return out;
}

std::optional<DecodedImage> decode_entry(std::string_view bytes,
                                         const EntryExpectation& expectation) {
    if (bytes.size() < kHeaderBytes + kChecksumBytes) {
        return std::nullopt;
    }
    if (std::memcmp(bytes.data(), kMagic.data(), kMagic.size()) != 0) {
        return std::nullopt;
    }
    const std::uint64_t stored_checksum = read_u64(bytes, bytes.size() - kChecksumBytes);
    if (checksum(bytes.substr(0, bytes.size() - kChecksumBytes)) != stored_checksum) {
        return std::nullopt;
    }

    DecodedImage image;
    const std::uint32_t version = read_u32(bytes, 4);
    image.width = read_u32(bytes, 8);
    image.height = read_u32(bytes, 12);
    image.source_width = read_u32(bytes, 16);
    image.source_height = read_u32(bytes, 20);
    const std::uint32_t format = read_u32(bytes, 24);
    const std::uint32_t stride = read_u32(bytes, 28);
    const std::uint32_t target_width = read_u32(bytes, 32);
    const std::uint32_t target_height = read_u32(bytes, 36);
    image.content_hash = read_u64(bytes, 40);
    const std::uint64_t rgba_size = read_u64(bytes, 48);

    if (version != expectation.format_version || image.content_hash != expectation.content_hash ||
        !valid_target(expectation.target, target_width, target_height)) {
        return std::nullopt;
    }
    if (format > static_cast<std::uint32_t>(ImageFormat::webp)) {
        return std::nullopt;
    }
    image.format = static_cast<ImageFormat>(format);
    if (image.width == 0 || image.height == 0 ||
        stride != static_cast<std::uint64_t>(image.width) * 4ULL ||
        rgba_size != static_cast<std::uint64_t>(stride) * image.height) {
        return std::nullopt;
    }
    const std::uint64_t payload = bytes.size() - kHeaderBytes - kChecksumBytes;
    if (rgba_size != payload) {
        return std::nullopt;
    }
    if (!within_limits(image, expectation.limits)) {
        return std::nullopt;
    }
    const auto* raster = reinterpret_cast<const std::uint8_t*>(bytes.data() + kHeaderBytes);
    image.rgba.assign(raster, raster + static_cast<std::size_t>(rgba_size));
    return image;
}

} // namespace tessera::rendering::image::disk_detail

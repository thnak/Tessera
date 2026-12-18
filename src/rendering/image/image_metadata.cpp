// SPDX-License-Identifier: MIT

#include "image_metadata_internal.hpp"

#include "webp_decode.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include <stb_image.h>

namespace tessera::rendering::image {
namespace {

constexpr std::size_t kMaxIccBytes = 4U * 1024U * 1024U;
constexpr std::size_t kMaxChunks = 8192U;
constexpr std::size_t kTiffTagLimit = 256U;

[[nodiscard]] std::uint16_t read_u16(std::span<const std::uint8_t> bytes, std::size_t offset,
                                     bool little) noexcept {
    if (offset + 2U > bytes.size()) {
        return 0;
    }
    const std::uint16_t a = bytes[offset];
    const std::uint16_t b = bytes[offset + 1U];
    return little ? static_cast<std::uint16_t>(a | (b << 8U))
                  : static_cast<std::uint16_t>((a << 8U) | b);
}

[[nodiscard]] std::uint32_t read_u32(std::span<const std::uint8_t> bytes, std::size_t offset,
                                     bool little) noexcept {
    if (offset + 4U > bytes.size()) {
        return 0;
    }
    std::uint32_t value = 0;
    if (little) {
        value = static_cast<std::uint32_t>(bytes[offset]) |
                (static_cast<std::uint32_t>(bytes[offset + 1U]) << 8U) |
                (static_cast<std::uint32_t>(bytes[offset + 2U]) << 16U) |
                (static_cast<std::uint32_t>(bytes[offset + 3U]) << 24U);
    } else {
        value = (static_cast<std::uint32_t>(bytes[offset]) << 24U) |
                (static_cast<std::uint32_t>(bytes[offset + 1U]) << 16U) |
                (static_cast<std::uint32_t>(bytes[offset + 2U]) << 8U) |
                static_cast<std::uint32_t>(bytes[offset + 3U]);
    }
    return value;
}

[[nodiscard]] std::uint32_t read_be32(std::span<const std::uint8_t> bytes,
                                      std::size_t offset) noexcept {
    return read_u32(bytes, offset, false);
}

[[nodiscard]] std::uint32_t read_le32(std::span<const std::uint8_t> bytes,
                                      std::size_t offset) noexcept {
    return read_u32(bytes, offset, true);
}

[[nodiscard]] std::uint16_t read_be16(std::span<const std::uint8_t> bytes,
                                      std::size_t offset) noexcept {
    return read_u16(bytes, offset, false);
}

[[nodiscard]] bool starts_with(std::span<const std::uint8_t> bytes,
                               std::string_view prefix) noexcept {
    return bytes.size() >= prefix.size() &&
           std::memcmp(bytes.data(), prefix.data(), prefix.size()) == 0;
}

[[nodiscard]] bool contains_ascii(std::span<const std::uint8_t> bytes,
                                  std::string_view needle) noexcept {
    if (needle.empty() || bytes.size() < needle.size()) {
        return false;
    }
    const auto* begin = reinterpret_cast<const char*>(bytes.data());
    const std::string_view haystack(begin, bytes.size());
    return haystack.find(needle) != std::string_view::npos;
}

// Minimal, bounded EXIF/TIFF reader: only tag 0x0112 (Orientation) in IFD0 is interpreted.
[[nodiscard]] ImageOrientation parse_exif_orientation(std::span<const std::uint8_t> tiff) noexcept {
    if (starts_with(tiff, std::string_view("Exif\0\0", 6U))) {
        tiff = tiff.subspan(6U);
    }
    if (tiff.size() < 8U) {
        return ImageOrientation::identity;
    }
    bool little = false;
    if (tiff[0] == 'I' && tiff[1] == 'I') {
        little = true;
    } else if (!(tiff[0] == 'M' && tiff[1] == 'M')) {
        return ImageOrientation::identity;
    }
    if (read_u16(tiff, 2U, little) != 42U) {
        return ImageOrientation::identity;
    }
    const std::uint32_t ifd = read_u32(tiff, 4U, little);
    if (ifd > tiff.size() || tiff.size() - ifd < 2U) {
        return ImageOrientation::identity;
    }
    std::size_t count = read_u16(tiff, ifd, little);
    count = std::min(count, kTiffTagLimit);
    for (std::size_t entry_index = 0; entry_index < count; ++entry_index) {
        const std::size_t entry = static_cast<std::size_t>(ifd) + 2U + entry_index * 12U;
        if (entry + 12U > tiff.size()) {
            break;
        }
        const std::uint16_t tag = read_u16(tiff, entry, little);
        const std::uint16_t type = read_u16(tiff, entry + 2U, little);
        const std::uint32_t n = read_u32(tiff, entry + 4U, little);
        if (tag != 0x0112U || type != 3U || n == 0U) {
            continue;
        }
        std::uint16_t value = 0;
        if (n == 1U) {
            value = read_u16(tiff, entry + 8U, little);
        } else {
            const std::uint32_t offset = read_u32(tiff, entry + 8U, little);
            if (offset >= tiff.size() || tiff.size() - offset < 2U) {
                continue;
            }
            value = read_u16(tiff, offset, little);
        }
        if (value >= 1U && value <= 8U) {
            return static_cast<ImageOrientation>(value);
        }
    }
    return ImageOrientation::identity;
}

class IccCollector {
public:
    explicit IccCollector(bool extract_profile) noexcept : extract(extract_profile) {}

    void note_chunk(std::uint32_t total, std::uint32_t sequence,
                    std::span<const std::uint8_t> payload) noexcept {
        present = true;
        if (!extract || failed) {
            return;
        }
        if (total == 0U || total > 255U || sequence == 0U || sequence > total) {
            fail(ImageError::malformed);
            return;
        }
        if (tagged_total != 0U && tagged_total != total) {
            fail(ImageError::malformed);
            return;
        }
        tagged_total = total;
        if (sequence > chunks.size()) {
            chunks.resize(sequence);
        }
        if (chunks[sequence - 1U].has_value()) {
            fail(ImageError::malformed);
            return;
        }
        if (payload.size() > kMaxIccBytes || total_bytes > kMaxIccBytes - payload.size()) {
            fail(ImageError::limit_exceeded);
            return;
        }
        chunks[sequence - 1U] = payload;
        total_bytes += payload.size();
    }

    void note_single(std::span<const std::uint8_t> profile) noexcept {
        present = true;
        if (!extract) {
            return;
        }
        if (profile.size() > kMaxIccBytes) {
            fail(ImageError::limit_exceeded);
            return;
        }
        profile_bytes.assign(profile.begin(), profile.end());
    }

    void fail(ImageError error) noexcept {
        failed = true;
        error_value = error;
    }

    [[nodiscard]] detail::ContainerMetadata finish() const {
        detail::ContainerMetadata result;
        result.icc_present = present;
        result.icc_failed = failed;
        result.icc_error = error_value;
        if (!present || failed) {
            return result;
        }
        if (chunks.empty()) {
            result.icc = profile_bytes;
            return result;
        }
        result.icc.reserve(total_bytes);
        for (std::size_t index = 0; index < static_cast<std::size_t>(tagged_total); ++index) {
            if (index >= chunks.size() || !chunks[index].has_value()) {
                result.icc.clear();
                result.icc_failed = true;
                result.icc_error = ImageError::malformed;
                return result;
            }
            const std::span<const std::uint8_t> piece = *chunks[index];
            result.icc.insert(result.icc.end(), piece.begin(), piece.end());
        }
        return result;
    }

    bool present = false;
    bool failed = false;
    ImageError error_value = ImageError::malformed;

    [[nodiscard]] bool extract_requested() const noexcept {
        return extract;
    }

private:
    bool extract = true;
    std::uint32_t tagged_total = 0U;
    std::uint64_t total_bytes = 0U;
    std::vector<std::optional<std::span<const std::uint8_t>>> chunks;
    std::vector<std::uint8_t> profile_bytes;
};

void parse_jpeg(std::span<const std::uint8_t> bytes, detail::ContainerMetadata& meta,
                IccCollector& icc, bool& malformed) {
    std::size_t pos = 2U;
    while (pos < bytes.size()) {
        if (bytes[pos] != 0xFFU) {
            malformed = true;
            return;
        }
        while (pos < bytes.size() && bytes[pos] == 0xFFU) {
            ++pos;
        }
        if (pos >= bytes.size()) {
            break;
        }
        const std::uint8_t marker = bytes[pos++];
        if (marker == 0xD9U) { // EOI
            break;
        }
        if (marker == 0x00U || marker == 0x01U || (marker >= 0xD0U && marker <= 0xD7U)) {
            continue; // stuffed byte, TEM, restart markers: no length
        }
        if (marker == 0xDAU) { // SOS: entropy-coded scan follows; metadata segments are before it
            break;
        }
        if (pos + 2U > bytes.size()) {
            malformed = true;
            return;
        }
        const std::size_t length = read_be16(bytes, pos);
        pos += 2U;
        if (length < 2U || length - 2U > bytes.size() - pos) {
            malformed = true;
            return;
        }
        const std::span<const std::uint8_t> payload = bytes.subspan(pos, length - 2U);
        pos += length - 2U;
        if (marker == 0xE1U) {
            if (starts_with(payload, std::string_view("Exif\0\0", 6U))) {
                meta.metadata.orientation = parse_exif_orientation(payload);
            } else if (starts_with(payload, std::string_view("http://ns.adobe.com/xap/1.0/\0", 29U)) &&
                       (contains_ascii(payload, "hdrgm:Version") ||
                        contains_ascii(payload, "hdrgm:GainMap"))) {
                meta.metadata.has_hdr_gain_map = true;
            }
        } else if (marker == 0xE2U &&
                   starts_with(payload, std::string_view("ICC_PROFILE\0", 12U))) {
            icc.present = true;
            if (payload.size() < 14U) {
                icc.fail(ImageError::malformed);
            } else {
                icc.note_chunk(payload[13U], payload[12U], payload.subspan(14U));
            }
        }
    }
}

void parse_png(std::span<const std::uint8_t> bytes, detail::ContainerMetadata& meta,
               IccCollector& icc, bool& malformed) {
    std::size_t pos = 8U;
    std::size_t chunks = 0U;
    while (pos + 8U <= bytes.size()) {
        if (++chunks > kMaxChunks) {
            malformed = true;
            return;
        }
        const std::uint32_t length = read_be32(bytes, pos);
        const std::span<const std::uint8_t> type = bytes.subspan(pos + 4U, 4U);
        if (bytes.size() - pos < 12U ||
            static_cast<std::uint64_t>(length) > bytes.size() - pos - 12U) {
            malformed = true;
            return;
        }
        const std::span<const std::uint8_t> payload = bytes.subspan(pos + 8U, length);
        pos += 12U + length;
        const std::string_view kind(reinterpret_cast<const char*>(type.data()), 4U);
        if (kind == "eXIf") {
            meta.metadata.orientation = parse_exif_orientation(payload);
        } else if (kind == "iCCP") {
            icc.present = true;
            if (!icc.extract_requested()) {
                continue;
            }
            const std::size_t nul = [&payload]() {
                for (std::size_t index = 0; index < payload.size(); ++index) {
                    if (payload[index] == 0U) {
                        return index;
                    }
                }
                return payload.size();
            }();
            if (nul >= payload.size() || nul + 2U > payload.size() ||
                payload[nul + 1U] != 0U) {
                icc.fail(ImageError::malformed);
            } else if (payload.size() - nul - 2U > kMaxIccBytes) {
                icc.fail(ImageError::limit_exceeded);
            } else if (payload.size() - nul - 2U >
                       static_cast<std::size_t>(std::numeric_limits<int>::max())) {
                icc.fail(ImageError::limit_exceeded);
            } else {
                const std::span<const std::uint8_t> compressed = payload.subspan(nul + 2U);
                std::vector<std::uint8_t> expanded(kMaxIccBytes);
                const int out = stbi_zlib_decode_buffer(
                    reinterpret_cast<char*>(expanded.data()),
                    static_cast<int>(expanded.size()),
                    reinterpret_cast<const char*>(compressed.data()),
                    static_cast<int>(compressed.size()));
                if (out < 0) {
                    icc.fail(ImageError::malformed);
                } else if (static_cast<std::size_t>(out) >= kMaxIccBytes) {
                    icc.fail(ImageError::limit_exceeded);
                } else {
                    expanded.resize(static_cast<std::size_t>(out));
                    icc.note_single(expanded);
                }
            }
        } else if (kind == "IEND") {
            return;
        }
    }
}

void parse_webp(std::span<const std::uint8_t> bytes, detail::ContainerMetadata& meta,
                IccCollector& icc, bool& malformed) {
    std::size_t pos = 12U;
    std::size_t chunks = 0U;
    while (pos + 8U <= bytes.size()) {
        if (++chunks > kMaxChunks) {
            malformed = true;
            return;
        }
        const std::span<const std::uint8_t> fourcc = bytes.subspan(pos, 4U);
        const std::uint32_t length = read_le32(bytes, pos + 4U);
        if (static_cast<std::uint64_t>(length) > bytes.size() - pos - 8U) {
            malformed = true;
            return;
        }
        const std::span<const std::uint8_t> payload = bytes.subspan(pos + 8U, length);
        pos += 8U + length + (length & 1U);
        if (pos > bytes.size()) {
            pos = bytes.size();
        }
        const std::string_view kind(reinterpret_cast<const char*>(fourcc.data()), 4U);
        if (kind == "EXIF") {
            meta.metadata.orientation = parse_exif_orientation(payload);
        } else if (kind == "ICCP") {
            icc.note_single(payload);
        } else if (kind == "XMP " && contains_ascii(payload, "hdrgm:")) {
            meta.metadata.has_hdr_gain_map = true;
        }
    }
}

} // namespace

namespace detail {

ContainerMetadata parse_image_container(std::span<const std::uint8_t> bytes,
                                        bool* container_malformed,
                                        bool extract_profile) noexcept {
    try {
        ContainerMetadata meta;
        bool malformed = false;
        IccCollector icc(extract_profile);
        const ImageFormat format = detect_format(bytes);
        if (format == ImageFormat::jpeg) {
            parse_jpeg(bytes, meta, icc, malformed);
        } else if (format == ImageFormat::png) {
            parse_png(bytes, meta, icc, malformed);
        } else if (format == ImageFormat::webp) {
            parse_webp(bytes, meta, icc, malformed);
        }
        ContainerMetadata result = icc.finish();
        result.metadata = meta.metadata;
        result.metadata.has_icc_profile = result.icc_present;
        if (container_malformed != nullptr) {
            *container_malformed = malformed;
        }
        return result;
    } catch (...) {
        if (container_malformed != nullptr) {
            *container_malformed = true;
        }
        return ContainerMetadata{};
    }
}

} // namespace detail

ImageMetadata read_image_metadata(std::span<const std::uint8_t> bytes) noexcept {
    return detail::parse_image_container(bytes, nullptr, false).metadata;
}

std::expected<std::vector<std::uint8_t>, ImageError>
extract_icc_profile(std::span<const std::uint8_t> bytes) {
    bool malformed = false;
    detail::ContainerMetadata meta = detail::parse_image_container(bytes, &malformed);
    if (meta.icc_present && meta.icc_failed) {
        return std::unexpected(meta.icc_error);
    }
    if (meta.icc_present) {
        meta.metadata.has_icc_profile = true;
        return meta.icc;
    }
    if (malformed) {
        return std::unexpected(ImageError::malformed);
    }
    return std::unexpected(ImageError::unsupported_format);
}

} // namespace tessera::rendering::image

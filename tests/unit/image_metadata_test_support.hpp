// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/image/image_metadata.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

namespace tessera::test::image_metadata {

namespace image = tessera::rendering::image;

inline bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "image_metadata: " << message << "\n";
    }
    return condition;
}

inline void push_be16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value >> 8U));
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
}

inline void push_be32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value >> 24U));
    out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
}

inline void push_le32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>(value >> 24U));
}

inline void push_s15(std::vector<std::uint8_t>& out, double value) {
    push_be32(out, static_cast<std::uint32_t>(
                       static_cast<std::int32_t>(std::llround(value * 65536.0))));
}

inline void push_bytes(std::vector<std::uint8_t>& out, std::string_view text) {
    out.insert(out.end(), text.begin(), text.end());
}

inline void write_be32(std::vector<std::uint8_t>& out, std::size_t offset, std::uint32_t value) {
    out[offset] = static_cast<std::uint8_t>(value >> 24U);
    out[offset + 1U] = static_cast<std::uint8_t>((value >> 16U) & 0xFFU);
    out[offset + 2U] = static_cast<std::uint8_t>((value >> 8U) & 0xFFU);
    out[offset + 3U] = static_cast<std::uint8_t>(value & 0xFFU);
}

inline std::array<std::uint8_t, 4> pixel_at(const image::DecodedImage& image, std::uint32_t x,
                                            std::uint32_t y) {
    const std::size_t index = (static_cast<std::size_t>(y) * image.width + x) * 4U;
    return {image.rgba[index], image.rgba[index + 1U], image.rgba[index + 2U],
            image.rgba[index + 3U]};
}

inline std::vector<std::uint8_t> make_tiff(std::uint16_t orientation) {
    std::vector<std::uint8_t> tiff;
    push_bytes(tiff, "II");
    tiff.push_back(42U);
    tiff.push_back(0U);
    push_le32(tiff, 8U);
    tiff.push_back(1U);
    tiff.push_back(0U);
    tiff.push_back(0x12U);
    tiff.push_back(0x01U);
    tiff.push_back(3U);
    tiff.push_back(0U);
    push_le32(tiff, 1U);
    tiff.push_back(static_cast<std::uint8_t>(orientation & 0xFFU));
    tiff.push_back(static_cast<std::uint8_t>(orientation >> 8U));
    tiff.push_back(0U);
    tiff.push_back(0U);
    push_le32(tiff, 0U);
    return tiff;
}

inline void append_jpeg_segment(std::vector<std::uint8_t>& out, std::uint8_t marker,
                                const std::vector<std::uint8_t>& payload) {
    out.push_back(0xFFU);
    out.push_back(marker);
    push_be16(out, static_cast<std::uint16_t>(payload.size() + 2U));
    out.insert(out.end(), payload.begin(), payload.end());
}

inline void append_icc_chunks(std::vector<std::uint8_t>& out,
                              const std::vector<std::uint8_t>& profile, bool reverse = false) {
    const std::size_t per = (profile.size() + 1U) / 2U;
    const std::vector<std::uint8_t> first(profile.begin(),
                                          profile.begin() + static_cast<std::ptrdiff_t>(per));
    const std::vector<std::uint8_t> second(profile.begin() + static_cast<std::ptrdiff_t>(per),
                                           profile.end());
    const auto chunk = [&out](std::uint8_t sequence, std::uint8_t total,
                              const std::vector<std::uint8_t>& bytes) {
        std::vector<std::uint8_t> payload;
        push_bytes(payload, std::string_view("ICC_PROFILE\0", 12U));
        payload.push_back(sequence);
        payload.push_back(total);
        payload.insert(payload.end(), bytes.begin(), bytes.end());
        append_jpeg_segment(out, 0xE2U, payload);
    };
    if (reverse) {
        chunk(2U, 2U, second);
        chunk(1U, 2U, first);
    } else {
        chunk(1U, 2U, first);
        chunk(2U, 2U, second);
    }
}

inline std::vector<std::uint8_t> make_jpeg(std::uint16_t orientation,
                                           const std::vector<std::uint8_t>* icc = nullptr,
                                           bool reverse_chunks = false) {
    std::vector<std::uint8_t> out = {0xFFU, 0xD8U};
    if (orientation != 0U) {
        std::vector<std::uint8_t> payload;
        push_bytes(payload, std::string_view("Exif\0\0", 6U));
        const std::vector<std::uint8_t> tiff = make_tiff(orientation);
        payload.insert(payload.end(), tiff.begin(), tiff.end());
        append_jpeg_segment(out, 0xE1U, payload);
    }
    if (icc != nullptr) {
        append_icc_chunks(out, *icc, reverse_chunks);
    }
    out.push_back(0xFFU);
    out.push_back(0xD9U);
    return out;
}

inline std::vector<std::uint8_t> make_png_chunk(std::string_view type,
                                                const std::vector<std::uint8_t>& data) {
    std::vector<std::uint8_t> out;
    push_be32(out, static_cast<std::uint32_t>(data.size()));
    push_bytes(out, type);
    out.insert(out.end(), data.begin(), data.end());
    push_be32(out, 0U); // the metadata scanner does not verify CRCs
    return out;
}

inline std::vector<std::uint8_t> zlib_store(const std::vector<std::uint8_t>& data) {
    std::vector<std::uint8_t> out = {0x78U, 0x01U, 0x01U};
    const std::uint16_t len = static_cast<std::uint16_t>(data.size());
    out.push_back(static_cast<std::uint8_t>(len & 0xFFU));
    out.push_back(static_cast<std::uint8_t>(len >> 8U));
    const std::uint16_t nlen = static_cast<std::uint16_t>(~len);
    out.push_back(static_cast<std::uint8_t>(nlen & 0xFFU));
    out.push_back(static_cast<std::uint8_t>(nlen >> 8U));
    out.insert(out.end(), data.begin(), data.end());
    std::uint32_t a = 1U;
    std::uint32_t b = 0U;
    for (const std::uint8_t byte : data) {
        a = (a + byte) % 65521U;
        b = (b + a) % 65521U;
    }
    push_be32(out, (b << 16U) | a);
    return out;
}

inline std::vector<std::uint8_t> make_png(std::uint16_t orientation,
                                         const std::vector<std::uint8_t>* icc = nullptr) {
    std::vector<std::uint8_t> out = {0x89U, 0x50U, 0x4EU, 0x47U,
                                     0x0DU, 0x0AU, 0x1AU, 0x0AU};
    if (orientation != 0U) {
        const std::vector<std::uint8_t> tiff = make_tiff(orientation);
        const std::vector<std::uint8_t> chunk = make_png_chunk("eXIf", tiff);
        out.insert(out.end(), chunk.begin(), chunk.end());
    }
    if (icc != nullptr) {
        std::vector<std::uint8_t> data;
        push_bytes(data, "test");
        data.push_back(0U);
        data.push_back(0U);
        const std::vector<std::uint8_t> compressed = zlib_store(*icc);
        data.insert(data.end(), compressed.begin(), compressed.end());
        const std::vector<std::uint8_t> chunk = make_png_chunk("iCCP", data);
        out.insert(out.end(), chunk.begin(), chunk.end());
    }
    const std::vector<std::uint8_t> iend = make_png_chunk("IEND", {});
    out.insert(out.end(), iend.begin(), iend.end());
    return out;
}

inline std::vector<std::uint8_t> make_webp(std::uint16_t orientation,
                                          const std::vector<std::uint8_t>* icc = nullptr) {
    std::vector<std::uint8_t> body;
    if (orientation != 0U) {
        const std::vector<std::uint8_t> tiff = make_tiff(orientation);
        push_bytes(body, "EXIF");
        push_le32(body, static_cast<std::uint32_t>(tiff.size()));
        body.insert(body.end(), tiff.begin(), tiff.end());
    }
    if (icc != nullptr) {
        push_bytes(body, "ICCP");
        push_le32(body, static_cast<std::uint32_t>(icc->size()));
        body.insert(body.end(), icc->begin(), icc->end());
        if ((icc->size() & 1U) != 0U) {
            body.push_back(0U);
        }
    }
    std::vector<std::uint8_t> out;
    push_bytes(out, "RIFF");
    push_le32(out, static_cast<std::uint32_t>(body.size() + 4U));
    push_bytes(out, "WEBP");
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

enum class TrcMode : std::uint8_t { identity, gamma_one, srgb_parametric };

inline constexpr std::array<std::array<double, 3>, 3> kSrgbD50Columns = {{
    {0.4360747, 0.2225045, 0.0139322},
    {0.3850649, 0.7168786, 0.0971045},
    {0.1430804, 0.0606169, 0.7141733},
}};

inline std::vector<std::uint8_t> make_icc(
    const std::array<std::array<double, 3>, 3>& columns, TrcMode mode = TrcMode::gamma_one) {
    const std::array<std::string_view, 6> names = {"rXYZ", "gXYZ", "bXYZ",
                                                   "rTRC", "gTRC", "bTRC"};
    std::array<std::vector<std::uint8_t>, 6> tags;
    for (std::size_t channel = 0; channel < 3U; ++channel) {
        push_bytes(tags[channel], "XYZ ");
        push_be32(tags[channel], 0U);
        for (std::size_t component = 0; component < 3U; ++component) {
            push_s15(tags[channel], columns[channel][component]);
        }
        std::vector<std::uint8_t>& trc = tags[3U + channel];
        if (mode == TrcMode::srgb_parametric) {
            push_bytes(trc, "para");
            push_be32(trc, 0U);
            push_be16(trc, 3U);
            push_be16(trc, 0U);
            push_s15(trc, 2.4);
            push_s15(trc, 1.0 / 1.055);
            push_s15(trc, 0.055 / 1.055);
            push_s15(trc, 1.0 / 12.92);
            push_s15(trc, 0.04045);
        } else {
            push_bytes(trc, "curv");
            push_be32(trc, 0U);
            if (mode == TrcMode::gamma_one) {
                push_be32(trc, 1U);
                push_be16(trc, 256U);
            } else {
                push_be32(trc, 0U);
            }
        }
    }
    std::vector<std::uint8_t> profile(128U + 4U + 6U * 12U, 0U);
    write_be32(profile, 12U, 0x6D6E7472U);
    write_be32(profile, 16U, 0x52474220U);
    write_be32(profile, 20U, 0x58595A20U);
    write_be32(profile, 36U, 0x61637370U);
    write_be32(profile, 128U, 6U);
    for (std::size_t index = 0; index < names.size(); ++index) {
        const std::size_t entry = 132U + index * 12U;
        const std::uint32_t offset = static_cast<std::uint32_t>(profile.size());
        const std::uint32_t size = static_cast<std::uint32_t>(tags[index].size());
        std::memcpy(profile.data() + entry, names[index].data(), 4U);
        write_be32(profile, entry + 4U, offset);
        write_be32(profile, entry + 8U, size);
        profile.insert(profile.end(), tags[index].begin(), tags[index].end());
    }
    write_be32(profile, 0U, static_cast<std::uint32_t>(profile.size()));
    return profile;
}

} // namespace tessera::test::image_metadata

// SPDX-License-Identifier: MIT

// Shared parts of the platform emitters: escapes, the ICO and ICNS containers, the size tables and
// the dispatch (docs/specs/app-identity-v1.md section 6).

#include "app_identity_emit.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::identity {
namespace {

void put_le16(std::string& out, std::uint32_t value) {
    out.push_back(static_cast<char>(value & 0xFFU));
    out.push_back(static_cast<char>((value >> 8U) & 0xFFU));
}

void put_le32(std::string& out, std::uint32_t value) {
    put_le16(out, value & 0xFFFFU);
    put_le16(out, (value >> 16U) & 0xFFFFU);
}

void put_be32(std::string& out, std::uint32_t value) {
    out.push_back(static_cast<char>((value >> 24U) & 0xFFU));
    out.push_back(static_cast<char>((value >> 16U) & 0xFFU));
    out.push_back(static_cast<char>((value >> 8U) & 0xFFU));
    out.push_back(static_cast<char>(value & 0xFFU));
}

// ICNS chunk types for the PNG payloads a Mac reads: the pixel size and the type that carries it.
// A size appears twice where it serves as both a 1x and a 2x image (32 is 16@2x, and so on).
struct IcnsChunk {
    std::string_view type;
    std::uint32_t size;
};
constexpr IcnsChunk kIcnsChunks[] = {
    {"icp4", 16},   {"icp5", 32}, {"icp6", 64}, {"ic07", 128}, {"ic08", 256}, {"ic09", 512},
    {"ic10", 1024}, {"ic11", 32}, {"ic12", 64}, {"ic13", 256}, {"ic14", 512},
};

} // namespace

std::string_view to_string(Platform platform) noexcept {
    switch (platform) {
    case Platform::Windows:
        return "windows";
    case Platform::Linux:
        return "linux";
    case Platform::Web:
        return "web";
    case Platform::Android:
        return "android";
    case Platform::MacOS:
        return "macos";
    case Platform::Cpp:
        return "cpp";
    }
    return "";
}

bool platform_from_string(std::string_view name, Platform& out) noexcept {
    for (const Platform platform : kAllPlatforms) {
        if (to_string(platform) == name) {
            out = platform;
            return true;
        }
    }
    return false;
}

std::vector<std::uint32_t> required_sizes(Platform platform) {
    switch (platform) {
    case Platform::Windows:
        return {16, 24, 32, 48, 64, 128, 256};
    case Platform::Linux:
        return {16, 24, 32, 48, 64, 128, 256, 512};
    case Platform::Web:
        return {16, 32, 48, 180, 192, 512};
    case Platform::Android:
        return {48, 72, 96, 144, 192, 512};
    case Platform::MacOS:
        return {16, 32, 64, 128, 256, 512, 1024};
    case Platform::Cpp:
        return {};
    }
    return {};
}

std::vector<std::uint32_t> required_sizes(const std::vector<Platform>& platforms) {
    std::vector<std::uint32_t> sizes;
    for (const Platform platform : platforms) {
        for (const std::uint32_t size : required_sizes(platform)) {
            sizes.push_back(size);
        }
    }
    std::sort(sizes.begin(), sizes.end());
    sizes.erase(std::unique(sizes.begin(), sizes.end()), sizes.end());
    return sizes;
}

std::string build_ico(const IconSet& icons, const std::vector<std::uint32_t>& sizes) {
    for (const std::uint32_t size : sizes) {
        if (icons.png.find(size) == icons.png.end()) {
            return {};
        }
    }
    std::string out;
    put_le16(out, 0); // reserved
    put_le16(out, 1); // type: icon
    put_le16(out, static_cast<std::uint32_t>(sizes.size()));
    std::uint32_t offset = 6U + 16U * static_cast<std::uint32_t>(sizes.size());
    for (const std::uint32_t size : sizes) {
        const std::string& png = icons.png.at(size);
        out.push_back(static_cast<char>(size >= 256 ? 0 : size)); // width
        out.push_back(static_cast<char>(size >= 256 ? 0 : size)); // height
        out.push_back(0);                                         // palette colours
        out.push_back(0);                                         // reserved
        put_le16(out, 1);                                         // planes
        put_le16(out, 32);                                        // bits per pixel
        put_le32(out, static_cast<std::uint32_t>(png.size()));
        put_le32(out, offset);
        offset += static_cast<std::uint32_t>(png.size());
    }
    for (const std::uint32_t size : sizes) {
        out += icons.png.at(size);
    }
    return out;
}

std::string build_icns(const IconSet& icons) {
    std::string body;
    for (const IcnsChunk& chunk : kIcnsChunks) {
        const auto found = icons.png.find(chunk.size);
        if (found == icons.png.end()) {
            return {};
        }
        body += chunk.type;
        put_be32(body, 8U + static_cast<std::uint32_t>(found->second.size()));
        body += found->second;
    }
    std::string out = "icns";
    put_be32(out, 8U + static_cast<std::uint32_t>(body.size()));
    out += body;
    return out;
}

std::string xml_escape(std::string_view text) {
    std::string out;
    for (const char c : text) {
        switch (c) {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        case '\'':
            out += "&apos;";
            break;
        default:
            out += c;
        }
    }
    return out;
}

std::string rc_escape(std::string_view text) {
    std::string out;
    for (const char c : text) {
        if (c == '"') {
            out += "\"\"";
        } else if (c == '\\') {
            out += "\\\\";
        } else {
            out += c;
        }
    }
    return out;
}

std::string json_escape(std::string_view text) {
    std::string out;
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if (c == '"') {
            out += "\\\"";
        } else if (c == '\\') {
            out += "\\\\";
        } else if (u < 0x20U) {
            static constexpr char kHex[] = "0123456789abcdef";
            out += "\\u00";
            out += kHex[u >> 4U];
            out += kHex[u & 0xFU];
        } else {
            out += c;
        }
    }
    return out;
}

std::string cpp_escape(std::string_view text) {
    std::string out;
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if (c == '"') {
            out += "\\\"";
        } else if (c == '\\') {
            out += "\\\\";
        } else if (u < 0x20U || u == 0x7FU) {
            out += '\\';
            out += static_cast<char>('0' + ((u >> 6U) & 7U));
            out += static_cast<char>('0' + ((u >> 3U) & 7U));
            out += static_cast<char>('0' + (u & 7U));
        } else {
            out += c;
        }
    }
    return out;
}

std::string desktop_escape(std::string_view text) {
    std::string out;
    for (const char c : text) {
        if (c == '\\') {
            out += "\\\\";
        } else if (c == '\n') {
            out += "\\n";
        } else if (c == '\t') {
            out += "\\t";
        } else if (c == '\r') {
            out += "\\r";
        } else {
            out += c;
        }
    }
    return out;
}

std::string truncate_code_points(std::string_view text, std::size_t max_code_points) {
    std::size_t count = 0;
    std::size_t end = 0;
    while (end < text.size()) {
        if ((static_cast<unsigned char>(text[end]) & 0xC0U) != 0x80U) {
            if (count == max_code_points) {
                break;
            }
            ++count;
        }
        ++end;
    }
    return std::string(text.substr(0, end));
}

std::vector<OutFile> emit_platform(Platform platform, const AppIdentity& identity,
                                   const IconSet& icons, std::vector<Diagnostic>& diagnostics) {
    const std::vector<std::uint32_t> sizes = required_sizes(platform);
    const bool have_icons = std::all_of(sizes.begin(), sizes.end(), [&](std::uint32_t size) {
        return icons.png.find(size) != icons.png.end();
    });
    if (!have_icons) {
        diagnostics.push_back(
            Diagnostic{Severity::Warning, "TESSERA_APP_ICON_NO_RASTER", "app.icon",
                       "the " + std::string(to_string(platform)) +
                           " icon files were not generated: this build has no SVG rasterizer and "
                           "app.icon.raster does not cover every size (configure with "
                           "TESSERA_ENABLE_THORVG=ON, or list a PNG for each size)"});
    }
    // The SVG master needs no rasterizer, so it stays available when the PNGs do not.
    IconSet svg_only;
    svg_only.svg = icons.svg;
    const IconSet& use = have_icons ? icons : svg_only;
    switch (platform) {
    case Platform::Windows:
        return emit_windows(identity, use, diagnostics);
    case Platform::Linux:
        return emit_linux(identity, use, diagnostics);
    case Platform::Web:
        return emit_web(identity, use, diagnostics);
    case Platform::Android:
        return emit_android(identity, use, diagnostics);
    case Platform::MacOS:
        return emit_macos(identity, use, diagnostics);
    case Platform::Cpp:
        return emit_cpp(identity);
    }
    return {};
}

} // namespace tessera::identity

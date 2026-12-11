// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

// The scheme rule for an `Image` source (#1300, owner decision 1): the scheme in the string decides
// the kind. A string with no scheme is a project asset, `https://` is a network resource, and every
// other scheme (`http:`, `file:`, `data:`, `blob:`, a protocol-relative `//host`) is rejected
// in V1. The compiler applies the rule to a literal `src` at build time (codegen mirrors these few
// lines because it must not include a UI header); the runtime applies the same function to a
// dynamic `src` and to every candidate the paint sink is about to load, so a rejected value is a
// failed source (the next candidate, then `onError`) and never reaches the network or the bundle.
namespace tessera::ui::paint {

enum class ImageSrcKind : std::uint8_t {
    empty = 0, // nothing to load
    asset,     // a project-relative embedded asset name
    network,   // an `https://host/...` URL
    rejected,  // a URL with any other scheme, or a malformed https URL
};

// A URL is longer than an asset name can be; the bound keeps the per-draw string work and the
// in-memory record keys bounded (the disk cache keys on a hash, so this is not a disk limit).
inline constexpr std::size_t kMaxImageUrlBytes = 2048;

[[nodiscard]] constexpr char image_src_lower(char c) noexcept {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

[[nodiscard]] constexpr ImageSrcKind classify_image_src(std::string_view src) noexcept {
    if (src.empty()) {
        return ImageSrcKind::empty;
    }
    if (src.size() >= 2 && src[0] == '/' && src[1] == '/') {
        return ImageSrcKind::rejected; // protocol-relative: the scheme is not stated
    }
    // RFC 3986 scheme: ALPHA *( ALPHA / DIGIT / "+" / "-" / "." ) ":" -- and only before the first
    // '/', so a project path that contains a ':' later is still an asset name (the asset charset
    // rejects it anyway).
    const std::size_t colon = src.find(':');
    const std::size_t slash = src.find('/');
    if (colon == std::string_view::npos || (slash != std::string_view::npos && slash < colon)) {
        return ImageSrcKind::asset;
    }
    if (colon == 0) {
        return ImageSrcKind::rejected;
    }
    for (std::size_t index = 0; index < colon; ++index) {
        const char c = src[index];
        const bool alpha = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        const bool other = (c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.';
        if (!alpha && !(index > 0 && other)) {
            return ImageSrcKind::asset; // not a scheme: a Windows drive letter is rejected below
        }
    }
    if (colon == 1) {
        return ImageSrcKind::rejected; // `C:\...` style absolute path
    }
    constexpr std::string_view kHttps = "https";
    bool https = colon == kHttps.size();
    for (std::size_t index = 0; https && index < colon; ++index) {
        https = image_src_lower(src[index]) == kHttps[index];
    }
    if (!https) {
        return ImageSrcKind::rejected;
    }
    // `https://` then a non-empty authority, and nothing a request line cannot carry.
    const std::string_view rest = src.substr(colon + 1);
    if (rest.size() < 3 || rest[0] != '/' || rest[1] != '/' || rest[2] == '/' ||
        src.size() > kMaxImageUrlBytes) {
        return ImageSrcKind::rejected;
    }
    for (const char c : src) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte <= 0x20 || byte == 0x7F) {
            return ImageSrcKind::rejected; // whitespace or a control character
        }
    }
    return ImageSrcKind::network;
}

} // namespace tessera::ui::paint

// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <string_view>

// Build-time image decode capability table per target platform (issue #1299 decision 2, #1359).
//
// The compiler settles as much as it can at build time: a source whose declared format a target
// cannot decode is dropped for that target rather than shipped as a candidate the runtime can only
// fail to decode. The table is a property of the target platform, not of the individual build, so
// the analyzer (which drops a `<source type>` during the `<picture>` rewrite) and codegen (which
// drops a structured `sources` group) read the same rows.
//
// V1's targets are `windows` and `linux` (docs/specs/project-config-v1.md `app.targets`), and both
// decode the framework's baseline formats: PNG, JPEG and WebP (`ImageFormat` in
// include/tessera/rendering/image/image_loader.hpp, the normative source). No AVIF/HEIC/JXL decoder
// is bundled (ADR-138 section 8.6), so a source of one of those formats is dropped for both. A
// target id outside the table keeps the baseline set: an unknown target cannot be assumed to decode
// less than the framework itself, and the CLI rejects a misspelled `--target` before the front end
// sees it.
namespace tessera::compiler {

struct ImageTargetDecoders {
    std::string_view target;
    bool png = false;
    bool jpeg = false;
    bool webp = false;
};

inline constexpr ImageTargetDecoders kImageTargetDecoders[] = {
    {"linux", true, true, true},
    {"windows", true, true, true},
};

// The decoder row of `target`, or null when the target is not in the table (including empty, the
// caller-specified baseline).
[[nodiscard]] constexpr const ImageTargetDecoders*
find_image_target_decoders(std::string_view target) noexcept {
    for (const ImageTargetDecoders& row : kImageTargetDecoders) {
        if (row.target == target) {
            return &row;
        }
    }
    return nullptr;
}

// True when `target` names a row of the capability table.
[[nodiscard]] constexpr bool image_target_known(std::string_view target) noexcept {
    return find_image_target_decoders(target) != nullptr;
}

// The media type of a `<source type>` value: parameters after `;` dropped and outer blanks
// trimmed. Case is folded by the comparison below, so callers need not normalize first.
[[nodiscard]] constexpr std::string_view image_media_type_of(std::string_view type) noexcept {
    const std::size_t semicolon = type.find(';');
    if (semicolon != std::string_view::npos) {
        type = type.substr(0, semicolon);
    }
    while (!type.empty() && (type.front() == ' ' || type.front() == '\t')) {
        type.remove_prefix(1);
    }
    while (!type.empty() && (type.back() == ' ' || type.back() == '\t')) {
        type.remove_suffix(1);
    }
    return type;
}

[[nodiscard]] constexpr bool image_ascii_iequals(std::string_view left,
                                                 std::string_view right) noexcept {
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t index = 0; index < left.size(); ++index) {
        char a = left[index];
        char b = right[index];
        if (a >= 'A' && a <= 'Z') {
            a = static_cast<char>(a - 'A' + 'a');
        }
        if (b >= 'A' && b <= 'Z') {
            b = static_cast<char>(b - 'A' + 'a');
        }
        if (a != b) {
            return false;
        }
    }
    return true;
}

// Whether `target` can decode the declared media type `type` (`type="image/avif"`, parameters and
// case ignored). An absent type (empty) is always decodable: nothing was declared, and the runtime
// decodes by signature. An unknown or empty target uses the baseline PNG/JPEG/WebP set.
[[nodiscard]] constexpr bool image_format_decodable(std::string_view target,
                                                    std::string_view type) noexcept {
    const std::string_view media = image_media_type_of(type);
    if (media.empty()) {
        return true;
    }
    const bool png = image_ascii_iequals(media, "image/png");
    const bool jpeg = image_ascii_iequals(media, "image/jpeg");
    const bool webp = image_ascii_iequals(media, "image/webp");
    const ImageTargetDecoders* row = find_image_target_decoders(target);
    if (row == nullptr) {
        return png || jpeg || webp;
    }
    return (png && row->png) || (jpeg && row->jpeg) || (webp && row->webp);
}

} // namespace tessera::compiler

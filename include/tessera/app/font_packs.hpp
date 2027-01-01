// SPDX-License-Identifier: MIT
//
// Loading the faces of font packs (docs/specs/theme-versions-v1.md section 5). An app names each
// pack's `font-pack.json`, not its files: a theme that takes a body family from one pack and a
// display family from another gets every face of both.
//
//   tessera::app::WindowOptions options;
//   const auto faces = tessera::app::add_font_packs(
//       options, {{"fonts/ibm-plex/font-pack.json", "fonts/display/font-pack.json"}});
//
// The same call fills `CaptureOptions` and `WindowDeviceOptions`. It reads the manifests on the
// calling thread, so call it at start-up; the faces themselves load as the other font paths do.

#pragma once

#include "tessera/ui/style/theme/font_pack.hpp"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace tessera::app {

// A manifest lists a few dozen faces; a larger file is not one.
inline constexpr std::size_t kMaxFontPackManifestBytes = 256 * 1024;

// The face files of every manifest, in manifest order, then pack order. Each `file` is resolved
// against the directory of its manifest. A manifest that cannot be read, is too large or does not
// parse is `TESSERA_FONT_PACK_MANIFEST`.
[[nodiscard]] inline std::expected<std::vector<std::string>, ui::style::FontPackError>
font_pack_faces(std::span<const std::string> manifests) {
    std::vector<std::string> faces;
    for (const std::string& manifest : manifests) {
        const auto fail = [&manifest](const std::string& why) {
            return std::unexpected(ui::style::FontPackError{ui::style::FontPackErrorCode::Manifest,
                                                            manifest + ": " + why});
        };
        std::ifstream in(manifest, std::ios::binary);
        if (!in) {
            return fail("cannot read the font pack");
        }
        std::string text(kMaxFontPackManifestBytes + 1, '\0');
        in.read(text.data(), static_cast<std::streamsize>(text.size()));
        text.resize(static_cast<std::size_t>(in.gcount()));
        if (text.size() > kMaxFontPackManifestBytes) {
            return fail("the manifest is larger than kMaxFontPackManifestBytes");
        }
        const auto pack = ui::style::parse_font_pack(text);
        if (!pack) {
            return fail(pack.error().message);
        }
        const std::filesystem::path directory = std::filesystem::path(manifest).parent_path();
        for (const ui::style::FontPackFile& font : pack->fonts) {
            faces.push_back((directory / font.file).generic_string());
        }
    }
    return faces;
}

// Adds the faces of `manifests` to `options`. With no `font_path` yet the first face of the first
// pack becomes it, and so the default family; every other face follows in `extra_font_paths`.
// `options` is unchanged on error.
template<class Options>
[[nodiscard]] std::expected<void, ui::style::FontPackError>
add_font_packs(Options& options, std::span<const std::string> manifests) {
    auto faces = font_pack_faces(manifests);
    if (!faces) {
        return std::unexpected(std::move(faces.error()));
    }
    for (std::string& face : *faces) {
        if (options.font_path.empty()) {
            options.font_path = std::move(face);
        } else {
            options.extra_font_paths.push_back(std::move(face));
        }
    }
    return {};
}

} // namespace tessera::app

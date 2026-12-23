// SPDX-License-Identifier: MIT
//
// Loading the faces of a text stack, shared by every driver. Device-free and thread-free, so a
// worker may run it (`font_load.cpp`) and the web driver may include it. Not a public header.

#pragma once

#include "tessera/ui/text/font_face.hpp"

#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace tessera::app::detail {

// The faces, primary first. A non-empty `font_data` (faces already in memory) replaces both paths
// and reads no file. Throws `std::invalid_argument` for an empty path and `std::runtime_error` for
// a face that cannot be loaded.
inline std::vector<ui::text::FontFace>
load_font_faces(const std::string& font_path, const std::vector<std::string>& extra_font_paths,
                std::span<const std::span<const std::uint8_t>> font_data) {
    std::vector<ui::text::FontFace> faces;
    if (!font_data.empty()) {
        for (const std::span<const std::uint8_t> bytes : font_data) {
            auto loaded = ui::text::FontFace::load_from_memory(bytes);
            if (!loaded) {
                throw std::runtime_error("tessera app window: failed to load embedded font: " +
                                         loaded.error().message);
            }
            faces.push_back(*loaded);
        }
        return faces;
    }
    const auto load = [&faces](const std::string& path) {
        if (path.empty()) {
            throw std::invalid_argument("tessera app window: a font path is required");
        }
        auto loaded = ui::text::FontFace::load_from_file(path);
        if (!loaded) {
            throw std::runtime_error("tessera app window: failed to load font " + path + ": " +
                                     loaded.error().message);
        }
        faces.push_back(*loaded);
    };
    load(font_path);
    for (const std::string& extra : extra_font_paths) {
        load(extra);
    }
    return faces;
}

} // namespace tessera::app::detail

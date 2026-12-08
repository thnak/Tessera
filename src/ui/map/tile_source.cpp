// SPDX-License-Identifier: MIT

#include "tessera/ui/map/tile_source.hpp"

namespace tessera::ui::map {

std::string TileSource::validate() const {
    if (url_template.find("{z}") == std::string::npos ||
        url_template.find("{x}") == std::string::npos ||
        url_template.find("{y}") == std::string::npos) {
        return "url_template needs {z}, {x} and {y}";
    }
    if (url_template.find("{s}") != std::string::npos && subdomains.empty()) {
        return "url_template uses {s} but subdomains is empty";
    }
    if (attribution.empty()) {
        return "attribution is required";
    }
    if (min_zoom < 0 || max_zoom > kMaxTileZoom || min_zoom > max_zoom) {
        return "zoom range must satisfy 0 <= min_zoom <= max_zoom <= 24";
    }
    if (tile_size < 64 || tile_size > 1024 || (tile_size % 8) != 0) {
        return "tile_size must be a multiple of 8 in [64, 1024]";
    }
    return {};
}

std::string TileSource::expand(TileId id) const {
    std::string out;
    out.reserve(url_template.size() + 24);
    for (std::size_t i = 0; i < url_template.size(); ++i) {
        if (url_template[i] == '{' && i + 2 < url_template.size() && url_template[i + 2] == '}') {
            const char key = url_template[i + 1];
            if (key == 'z' || key == 'x' || key == 'y') {
                out += std::to_string(key == 'z' ? id.z : (key == 'x' ? id.x : id.y));
                i += 2;
                continue;
            }
            if (key == 's' && !subdomains.empty()) {
                out += subdomains[static_cast<std::size_t>(id.x + id.y) % subdomains.size()];
                i += 2;
                continue;
            }
        }
        out += url_template[i];
    }
    return out;
}

} // namespace tessera::ui::map

// SPDX-License-Identifier: MIT

#include "tessera/ui/map/procedural_tiles.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>

namespace tessera::ui::map {

namespace {

// 5x7 glyphs for '0'..'9' and '/', one byte per row, bit 4 = leftmost column.
constexpr std::uint8_t kGlyphs[11][7] = {
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}, {0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E},
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E},
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C},
    {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10}};

void put(std::vector<std::uint8_t>& px, int size, int x, int y, std::uint8_t r, std::uint8_t g,
         std::uint8_t b) {
    if (x < 0 || y < 0 || x >= size || y >= size) {
        return;
    }
    std::uint8_t* p = px.data() + (static_cast<std::size_t>(y) * size + x) * 4U;
    p[0] = r;
    p[1] = g;
    p[2] = b;
    p[3] = 255;
}

void draw_label(std::vector<std::uint8_t>& px, int size, const std::string& text) {
    const int len = static_cast<int>(text.size());
    const int scale = std::clamp((size - 8) / (6 * len), 1, 3);
    const int width = len * 6 * scale - scale;
    const int x0 = (size - width) / 2;
    const int y0 = (size - 7 * scale) / 2;
    for (int i = 0; i < len; ++i) {
        const char c = text[static_cast<std::size_t>(i)];
        const int glyph = c == '/' ? 10 : c - '0';
        for (int row = 0; row < 7; ++row) {
            for (int col = 0; col < 5; ++col) {
                if (((kGlyphs[glyph][row] >> (4 - col)) & 1U) == 0U) {
                    continue;
                }
                for (int dy = 0; dy < scale; ++dy) {
                    for (int dx = 0; dx < scale; ++dx) {
                        put(px, size, x0 + (i * 6 + col) * scale + dx, y0 + row * scale + dy, 24,
                            28, 44);
                    }
                }
            }
        }
    }
}

} // namespace

TileSource procedural_source(int tile_size) {
    TileSource s;
    s.url_template = "procedural://{z}/{x}/{y}";
    s.attribution = "Procedural test tiles, no map data";
    s.min_zoom = 0;
    s.max_zoom = 18;
    s.tile_size = tile_size;
    return s;
}

TilePixels render_procedural_tile(TileId id, int tile_size) {
    TilePixels out;
    out.size = tile_size;
    out.rgba.resize(static_cast<std::size_t>(tile_size) * tile_size * 4U);
    const std::int64_t world = static_cast<std::int64_t>(tile_size) << id.z;
    const int checker = ((id.x + id.y) & 1) != 0 ? 10 : 0;
    for (int py = 0; py < tile_size; ++py) {
        const std::int64_t gy = static_cast<std::int64_t>(id.y) * tile_size + py;
        for (int px = 0; px < tile_size; ++px) {
            const std::int64_t gx = static_cast<std::int64_t>(id.x) * tile_size + px;
            int r = 40 + static_cast<int>(gx * 160 / world) + checker;
            int g = 70 + static_cast<int>(gy * 140 / world) + checker;
            int b = 140 + checker;
            if (px == 0 || py == 0) {
                r -= 40;
                g -= 40;
                b -= 40;
            }
            put(out.rgba, tile_size, px, py, static_cast<std::uint8_t>(std::clamp(r, 0, 255)),
                static_cast<std::uint8_t>(std::clamp(g, 0, 255)),
                static_cast<std::uint8_t>(std::clamp(b, 0, 255)));
        }
    }
    draw_label(out.rgba, tile_size,
               std::to_string(id.z) + "/" + std::to_string(id.x) + "/" + std::to_string(id.y));
    return out;
}

TileFetcher procedural_fetcher(ProceduralOptions options) {
    return [options = std::move(options)](const TileRequest& request,
                                          runtime::CancellationToken token, TileFetchDone done) {
        auto work = [request, options, done = std::move(done)]() {
            TileFetchResult result;
            if (options.fail && options.fail(request.id)) {
                result.status = TileFetchStatus::Failed;
            } else {
                result.status = TileFetchStatus::Ok;
                result.pixels = render_procedural_tile(request.id, request.tile_size);
            }
            done(std::move(result));
        };
        if (options.executor != nullptr) {
            (void)options.executor->post(std::move(work), std::move(token));
        } else {
            work();
        }
    };
}

} // namespace tessera::ui::map

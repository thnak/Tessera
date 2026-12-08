// SPDX-License-Identifier: MIT

#include "tessera/ui/map/map_raster.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::map {

namespace {

// Source window inside a tile: origin and edge length in tile pixels (an ancestor's quadrant).
struct SrcWindow {
    int x0 = 0, y0 = 0, span = 0;
};

void fill(MapImage& img, MapColor c) {
    for (std::size_t i = 0; i < img.rgba.size(); i += 4) {
        img.rgba[i] = c.r;
        img.rgba[i + 1] = c.g;
        img.rgba[i + 2] = c.b;
        img.rgba[i + 3] = 255;
    }
}

void fill_rect(MapImage& img, int x0, int y0, int x1, int y1, MapColor c) {
    for (int y = std::max(y0, 0); y < std::min(y1, img.height); ++y) {
        for (int x = std::max(x0, 0); x < std::min(x1, img.width); ++x) {
            std::uint8_t* p = img.rgba.data() + (static_cast<std::size_t>(y) * img.width + x) * 4U;
            p[0] = c.r;
            p[1] = c.g;
            p[2] = c.b;
            p[3] = 255;
        }
    }
}

// Bilinear in 8.8 fixed point, texel centres aligned; an exact copy at 1:1.
void blit(MapImage& img, const TilePixels& tile, const SrcWindow& win, int x0, int y0, int x1,
          int y1) {
    const int dw = x1 - x0;
    const int dh = y1 - y0;
    if (dw <= 0 || dh <= 0) {
        return;
    }
    const bool copy = dw == win.span && dh == win.span;
    const std::int64_t lo_x = static_cast<std::int64_t>(win.x0) * 256;
    const std::int64_t hi_x = static_cast<std::int64_t>(win.x0 + win.span - 1) * 256;
    const std::int64_t lo_y = static_cast<std::int64_t>(win.y0) * 256;
    const std::int64_t hi_y = static_cast<std::int64_t>(win.y0 + win.span - 1) * 256;
    const auto texel = [&](int tx, int ty) {
        return tile.rgba.data() + (static_cast<std::size_t>(ty) * tile.size + tx) * 4U;
    };
    for (int y = std::max(y0, 0); y < std::min(y1, img.height); ++y) {
        const std::int64_t v = std::clamp<std::int64_t>(
            lo_y + (static_cast<std::int64_t>(2 * (y - y0) + 1) * win.span * 128) / dh - 128, lo_y,
            hi_y);
        for (int x = std::max(x0, 0); x < std::min(x1, img.width); ++x) {
            std::uint8_t* d = img.rgba.data() + (static_cast<std::size_t>(y) * img.width + x) * 4U;
            if (copy) {
                const std::uint8_t* s = texel(win.x0 + (x - x0), win.y0 + (y - y0));
                d[0] = s[0];
                d[1] = s[1];
                d[2] = s[2];
                d[3] = 255;
                continue;
            }
            const std::int64_t u = std::clamp<std::int64_t>(
                lo_x + (static_cast<std::int64_t>(2 * (x - x0) + 1) * win.span * 128) / dw - 128,
                lo_x, hi_x);
            const int ix = static_cast<int>(u >> 8), iy = static_cast<int>(v >> 8);
            const int fx = static_cast<int>(u & 255), fy = static_cast<int>(v & 255);
            const int ix1 = std::min(ix + 1, win.x0 + win.span - 1);
            const int iy1 = std::min(iy + 1, win.y0 + win.span - 1);
            const std::uint8_t* a = texel(ix, iy);
            const std::uint8_t* b = texel(ix1, iy);
            const std::uint8_t* c = texel(ix, iy1);
            const std::uint8_t* e = texel(ix1, iy1);
            for (int ch = 0; ch < 3; ++ch) {
                const int top = a[ch] * (256 - fx) + b[ch] * fx;
                const int bottom = c[ch] * (256 - fx) + e[ch] * fx;
                d[ch] = static_cast<std::uint8_t>((top * (256 - fy) + bottom * fy + 32768) >> 16);
            }
            d[3] = 255;
        }
    }
}

// Nearest cached ancestor, up to four levels up; returns the pixels and the quadrant window.
const TilePixels* find_ancestor(TileCache& cache, TileId id, int tile_size, SrcWindow& win) {
    TileId anc = id;
    for (int depth = 1; depth <= 4 && anc.z > 0; ++depth) {
        anc = parent_tile(anc);
        if (const TilePixels* px = cache.get(anc)) {
            const int span = tile_size >> depth;
            const int mask = (1 << depth) - 1;
            win = {(id.x & mask) * span, (id.y & mask) * span, span};
            return px;
        }
    }
    return nullptr;
}

void blend(std::uint8_t* d, MapColor c, int alpha) {
    const int a = alpha * c.a / 255;
    d[0] = static_cast<std::uint8_t>((c.r * a + d[0] * (255 - a) + 127) / 255);
    d[1] = static_cast<std::uint8_t>((c.g * a + d[1] * (255 - a) + 127) / 255);
    d[2] = static_cast<std::uint8_t>((c.b * a + d[2] * (255 - a) + 127) / 255);
}

// Anti-aliased annulus [r_in, r_out] centred on the pixel centre (cx + 0.5, cy + 0.5).
void disc(MapImage& img, int cx, int cy, double r_out, double r_in, MapColor c) {
    const int reach = static_cast<int>(std::ceil(r_out)) + 1;
    for (int y = std::max(cy - reach, 0); y <= std::min(cy + reach, img.height - 1); ++y) {
        for (int x = std::max(cx - reach, 0); x <= std::min(cx + reach, img.width - 1); ++x) {
            const double dx = x - cx;
            const double dy = y - cy;
            const double dist = std::sqrt(dx * dx + dy * dy);
            const double inner = r_in <= 0.0 ? 1.0 : std::clamp(dist - r_in + 0.5, 0.0, 1.0);
            const double cover = std::clamp(r_out + 0.5 - dist, 0.0, 1.0) * inner;
            const int alpha = static_cast<int>(cover * 255.0 + 0.5);
            if (alpha > 0) {
                blend(img.rgba.data() + (static_cast<std::size_t>(y) * img.width + x) * 4U, c,
                      alpha);
            }
        }
    }
}

} // namespace

void plan_tiles(const MapViewport& view, const TileSource& source, std::vector<VisibleTile>& out) {
    view.visible_tiles(view.tile_zoom(source.min_zoom, source.max_zoom), out);
}

RasterStats compose_map(const MapViewport& view, const TileSource& source, TileCache& cache,
                        const MarkerLayer& markers, std::optional<std::uint32_t> focused_marker,
                        const MapStyle& style, MapImage& image) {
    RasterStats stats;
    const int w = static_cast<int>(view.width);
    const int h = static_cast<int>(view.height);
    if (image.width != w || image.height != h) {
        image.resize(w, h);
    }
    fill(image, style.background);
    std::vector<VisibleTile> tiles;
    plan_tiles(view, source, tiles);
    // Far tiles first so the centre ones (the ones the user looks at) are the last word.
    for (auto it = tiles.rbegin(); it != tiles.rend(); ++it) {
        const SrcWindow whole{0, 0, source.tile_size};
        if (const TilePixels* px = cache.get(it->id)) {
            blit(image, *px, whole, it->x0, it->y0, it->x1, it->y1);
            ++stats.tiles_drawn;
            continue;
        }
        SrcWindow win;
        if (const TilePixels* anc = find_ancestor(cache, it->id, source.tile_size, win)) {
            blit(image, *anc, win, it->x0, it->y0, it->x1, it->y1);
            ++stats.tiles_fallback;
            continue;
        }
        fill_rect(image, it->x0, it->y0, it->x1, it->y1, style.missing_tile);
        ++stats.tiles_missing;
    }
    for (const Marker& m : markers.markers()) {
        const ScreenPoint s = view.to_screen(m.position);
        const double r = m.radius;
        if (s.x < -r - 8 || s.y < -r - 8 || s.x > view.width + r + 8 || s.y > view.height + r + 8) {
            continue;
        }
        const int cx = static_cast<int>(std::floor(s.x));
        const int cy = static_cast<int>(std::floor(s.y));
        if (focused_marker && *focused_marker == m.id) {
            disc(image, cx, cy, r + 6.0, r + 3.5, style.focus_ring);
        }
        disc(image, cx, cy, r + 2.0, 0.0, style.marker_ring);
        disc(image, cx, cy, r, 0.0, m.color);
        ++stats.markers_drawn;
    }
    return stats;
}

} // namespace tessera::ui::map

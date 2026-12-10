// SPDX-License-Identifier: MIT
//
// Map pixels from procedural tiles through the software compositor: analytic checks, determinism
// and a bit-exact golden against tests/golden/baseline/map/map_panels.png. Regenerate with
// --update-goldens on the reference host (x86-64 Linux).

#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/map/map_raster.hpp"
#include "tessera/ui/map/procedural_tiles.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_MAP_GOLDEN_DIR
#error "TESSERA_MAP_GOLDEN_DIR must point at tests/golden/baseline/map"
#endif

namespace {
int g_failures = 0;
void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

using namespace tessera::ui::map;

bool update_goldens = false;
constexpr int kPanelW = 200;
constexpr int kPanelH = 160;
constexpr int kGap = 8;
constexpr int kImageW = 3 * kPanelW + 4 * kGap;
constexpr int kImageH = kPanelH + 2 * kGap;

void load_levels(TileCache& cache, const MapViewport& view, const TileSource& src, int z_offset) {
    std::vector<VisibleTile> tiles;
    view.visible_tiles(view.tile_zoom(src.min_zoom, src.max_zoom) + z_offset, tiles);
    for (const VisibleTile& t : tiles) {
        (void)cache.put(t.id, render_procedural_tile(t.id, src.tile_size));
    }
}

MapViewport make_view(double zoom, LatLng c) {
    MapViewport v;
    v.center = c;
    v.zoom = zoom;
    v.width = kPanelW;
    v.height = kPanelH;
    v.clamp();
    return v;
}

MarkerLayer markers() {
    MarkerLayer m;
    (void)m.add({1, {47.37, 8.54}, "Zurich", {214, 40, 57, 255}, 8});
    (void)m.add({2, {46.95, 7.45}, "Bern", {30, 120, 70, 255}, 6});
    (void)m.add({3, {46.2, 6.14}, "Geneva", {240, 170, 0, 255}, 10});
    return m;
}

struct Panels {
    MapImage image;
    RasterStats exact, fractional, fallback;
};

Panels render_panels() {
    const TileSource src = procedural_source();
    const MapStyle style;
    Panels out;
    out.image.resize(kImageW, kImageH);
    for (std::size_t i = 0; i < out.image.rgba.size(); i += 4) {
        out.image.rgba[i] = 30;
        out.image.rgba[i + 1] = 34;
        out.image.rgba[i + 2] = 44;
        out.image.rgba[i + 3] = 255;
    }
    const auto paste = [&](const MapImage& p, int index) {
        for (int y = 0; y < kPanelH; ++y) {
            for (int x = 0; x < kPanelW; ++x) {
                const std::size_t s = (static_cast<std::size_t>(y) * kPanelW + x) * 4U;
                const std::size_t d = (static_cast<std::size_t>(y + kGap) * kImageW + kGap +
                                       index * (kPanelW + kGap) + x) *
                                      4U;
                for (int c = 0; c < 4; ++c) {
                    out.image.rgba[d + c] = p.rgba[s + c];
                }
            }
        }
    };
    MapImage panel;
    {
        // Integer zoom on a tile corner: every pixel is a 1:1 copy.
        const MapViewport v = make_view(4.0, {0.0, 0.0});
        TileCache cache;
        load_levels(cache, v, src, 0);
        out.exact = compose_map(v, src, cache, MarkerLayer{}, std::nullopt, style, panel);
        paste(panel, 0);
    }
    {
        const MapViewport v = make_view(5.37, {47.0, 8.0});
        TileCache cache;
        load_levels(cache, v, src, 0);
        out.fractional = compose_map(v, src, cache, markers(), 2u, style, panel);
        paste(panel, 1);
    }
    {
        // Only the coarser level is cached: parent fallback, scaled up, then markers on top.
        const MapViewport v = make_view(5.0, {47.0, 8.0});
        TileCache cache;
        load_levels(cache, v, src, -1);
        out.fallback = compose_map(v, src, cache, markers(), std::nullopt, style, panel);
        paste(panel, 2);
    }
    return out;
}

void analytic() {
    const Panels p = render_panels();
    expect(p.exact.tiles_drawn > 0 && p.exact.tiles_fallback == 0 && p.exact.tiles_missing == 0,
           "the exact panel draws only real tiles");
    expect(p.fractional.tiles_drawn > 0 && p.fractional.markers_drawn == 3,
           "the fractional panel has its markers");
    expect(p.fallback.tiles_drawn == 0 && p.fallback.tiles_fallback > 0 &&
               p.fallback.tiles_missing == 0,
           "the coarse-only panel is all fallback");
    // View centre of panel 0 is world (4096, 4096) at z4: pixel (100, 80) is tile 4/8/8 at (100-?).
    const TileSource src = procedural_source();
    const TilePixels tile = render_procedural_tile({4, 8, 8}, src.tile_size);
    const std::size_t at = (static_cast<std::size_t>(kGap + 80) * kImageW + kGap + 100) * 4U;
    // Centre pixel (100, 80) maps to tile pixel (0, 0) of 4/8/8 (the centre is on a tile corner).
    bool same = true;
    for (int c = 0; c < 3; ++c) {
        same = same && p.image.rgba[at + c] == tile.rgba[c];
    }
    expect(same, "an integer-zoom corner-aligned pixel equals the tile's own pixel");
}

void deterministic() {
    expect(render_panels().image.rgba == render_panels().image.rgba,
           "two runs produce identical bytes");
}

bool check_golden(const MapImage& image) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_MAP_GOLDEN_DIR) / "map_panels.png";
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), image.width, image.height, 4,
                                         image.rgba.data(), image.width * 4);
        tessera::testing::out() << "map-golden: wrote " << baseline.string() << "\n";
        return wrote != 0;
    }
    int width = 0, height = 0, channels = 0;
    stbi_uc* decoded =
        stbi_load(baseline.string().c_str(), &width, &height, &channels, STBI_rgb_alpha);
    if (decoded == nullptr) {
        std::fprintf(stderr, "cannot read baseline %s\n", baseline.string().c_str());
        return false;
    }
    const std::vector<std::uint8_t> expected(decoded, decoded + static_cast<std::size_t>(width) *
                                                                    height * 4U);
    stbi_image_free(decoded);
    const auto diff = tessera::rendering::golden::compare_rgba(
        {static_cast<std::uint32_t>(image.width), static_cast<std::uint32_t>(image.height)},
        image.rgba, {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)},
        expected, 0);
    return diff.mismatched == 0 && !diff.size_mismatch;
}

void golden() {
    expect(check_golden(render_panels().image), "the panels match the baseline bit-exactly");
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--update-goldens") {
            update_goldens = true;
        }
    }
    analytic();
    deterministic();
    golden();
    if (g_failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::puts("map_golden: ok");
    return 0;
}

// SPDX-License-Identifier: MIT
//
// PathTextureCache with a dash phase that moves every frame (an animated `stroke-dashoffset`): the
// animation settles on a few textures it writes again, the icons in the LRU keep their entries, a
// texture is never written while the frame that drew it may still run, and a phase that stands
// still is served without a raster. A fake device, no GPU.

#include "path_texture_cache_test_fakes.hpp"
#include "tessera/rendering/path/path_texture_cache.hpp"
#include "tessera/rendering/path/path_texture_key.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstdint>

namespace {

using tessera::test::path_texture::expect;
using tessera::test::path_texture::FakeDevice;
using tessera::test::path_texture::FakeTexture;
using tessera::test::path_texture::PatternRasterizer;
using tessera::test::path_texture::triangle_path;

namespace path = tessera::rendering::path;
namespace rhi = tessera::rendering::rhi;

constexpr std::uint32_t kBox = 32;
constexpr std::uint64_t kGeometry = 77;

// The key `make_vector_override_texture_key` builds: the phase is in the path identity, the
// geometry identity stays.
path::PathTextureKey phase_key(std::uint64_t phase, std::uint64_t geometry = kGeometry) {
    path::PathTextureKey key;
    key.path_id = geometry * 100'000U + phase;
    key.path_version = 1;
    key.width = kBox;
    key.height = kBox;
    key.document = true;
    key.document_geometry_id = geometry;
    key.document_geometry_version = 1;
    return key;
}

path::PathTextureCacheConfig config_with(std::uint32_t max_entries) {
    path::PathTextureCacheConfig config;
    config.max_entries = max_entries;
    config.max_bytes = 1U << 20;
    return config;
}

const rhi::Texture* draw(path::PathTextureCache& cache, const path::PathTextureKey& key,
                         float phase) {
    const std::array<float, 1> dash_phase{phase};
    const auto texture = cache.acquire(key, triangle_path(), dash_phase);
    return texture.has_value() ? texture->texture : nullptr;
}

bool moving_phase_reuses_textures() {
    FakeDevice device;
    PatternRasterizer rasterizer;
    path::PathTextureCache cache(device, rasterizer, config_with(8));
    const auto icon = triangle_path();
    const auto icon_key = path::make_path_texture_key(1, 1, kBox, kBox, 1000, icon);
    bool ok = expect(cache.acquire(icon_key, icon).has_value(), "the icon is cached");

    const rhi::Texture* previous = nullptr;
    for (std::uint64_t frame = 0; frame < 200; ++frame) {
        const rhi::Texture* texture = draw(cache, phase_key(frame), static_cast<float>(frame));
        ok = expect(texture != nullptr && texture != previous,
                    "a frame never writes the texture the previous frame drew") &&
             ok;
        previous = texture;
        cache.end_frame();
    }
    const auto stats = cache.stats();
    ok = expect(device.textures_created <= 5, "200 phases create at most a handful of textures") &&
         ok;
    ok = expect(stats.phase_reuses >= 196 && stats.phase_textures <= 3,
                "the rest are written into the animation's own textures") &&
         ok;
    ok = expect(stats.evictions == 0 && stats.entries == 2, "the LRU is left alone") && ok;
    const std::uint32_t rasters = rasterizer.calls;
    ok = expect(cache.acquire(icon_key, icon).has_value() && rasterizer.calls == rasters,
                "the icon is still a hit") &&
         ok;

    // The animation ends: the last phase is a hit for as long as it is drawn, and the others go.
    for (int frame = 0; frame < 300; ++frame) {
        ok = expect(draw(cache, phase_key(199), 199.0f) == previous, "a resting phase is a hit") &&
             ok;
        cache.end_frame();
    }
    ok = expect(rasterizer.calls == rasters && cache.stats().phase_textures == 1,
                "a resting phase rasterizes nothing and keeps one texture") &&
         ok;
    return ok;
}

// The driver skips end_frame() while an older frame still runs: nothing is free until it does.
bool frames_in_flight_are_not_overwritten() {
    FakeDevice device;
    PatternRasterizer rasterizer;
    path::PathTextureCache cache(device, rasterizer, config_with(8));
    std::array<const rhi::Texture*, 4> textures{};
    for (std::uint64_t frame = 0; frame < textures.size(); ++frame) {
        textures[frame] = draw(cache, phase_key(frame), static_cast<float>(frame));
    }
    bool ok = true;
    for (std::size_t a = 0; a < textures.size(); ++a) {
        for (std::size_t b = a + 1; b < textures.size(); ++b) {
            ok = expect(textures[a] != textures[b], "no reuse before a frame boundary") && ok;
        }
    }
    // Past the pool's bound (half of 8 entries) the LRU takes over instead of failing.
    for (std::uint64_t frame = 4; frame < 10; ++frame) {
        ok = expect(draw(cache, phase_key(frame), static_cast<float>(frame)) != nullptr,
                    "a full pool still serves the draw") &&
             ok;
    }
    ok = expect(cache.stats().phase_textures == 4, "the pool stays inside its bound") && ok;
    return ok;
}

// Two nodes with one geometry at different resting phases: each keeps its texture.
bool resting_phases_of_one_geometry() {
    FakeDevice device;
    PatternRasterizer rasterizer;
    path::PathTextureCache cache(device, rasterizer, config_with(8));
    for (int frame = 0; frame < 10; ++frame) {
        (void)draw(cache, phase_key(1), 1.0f);
        (void)draw(cache, phase_key(2), 2.0f);
        cache.end_frame();
    }
    return expect(rasterizer.calls == 2, "two resting phases are rasterized once each");
}

bool device_loss_drops_the_textures() {
    FakeDevice device;
    PatternRasterizer rasterizer;
    path::PathTextureCache cache(device, rasterizer, config_with(8));
    (void)draw(cache, phase_key(1), 1.0f);
    (void)draw(cache, phase_key(2), 2.0f);
    cache.notify_device_lost();
    return expect(FakeTexture::live_count == 0 && cache.stats().phase_textures == 0,
                  "a lost device leaves no texture alive");
}

} // namespace

int main() {
    bool ok = moving_phase_reuses_textures();
    ok = frames_in_flight_are_not_overwritten() && ok;
    ok = resting_phases_of_one_geometry() && ok;
    ok = device_loss_drops_the_textures() && ok;
    if (!ok) {
        tessera::testing::err() << "path_phase_reuse: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "path_phase_reuse: ok\n";
    return 0;
}

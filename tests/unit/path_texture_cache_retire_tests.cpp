// SPDX-License-Identifier: MIT
//
// When PathTextureCache destroys an evicted texture (fake device, no GPU): never during the frame,
// however many it evicts, and at a boundary only once the frames that may sample it finished.

#include "path_texture_cache_test_fakes.hpp"
#include "tessera/rendering/path/path_texture_cache.hpp"
#include "tessera/rendering/path/path_texture_key.hpp"

#include <cstddef>
#include <cstdint>

namespace {

using tessera::test::path_texture::expect;
using tessera::test::path_texture::FakeDevice;
using tessera::test::path_texture::PatternRasterizer;
using tessera::test::path_texture::triangle_path;

namespace path = tessera::rendering::path;

[[nodiscard]] path::PathTextureKey key_for(std::uint64_t id, const path::PathShape& shape) {
    return path::make_path_texture_key(id, 1, 32, 32, 1000, shape);
}

bool evicted_texture_outlives_the_frame() {
    FakeDevice device;
    PatternRasterizer rasterizer;
    path::PathTextureCacheConfig one_entry;
    one_entry.max_entries = 1;
    path::PathTextureCache cache(device, rasterizer, one_entry);
    const auto shape = triangle_path();
    const std::size_t baseline = tessera::test::path_texture::FakeTexture::live_count;

    const auto first = cache.acquire(key_for(200, shape), shape);
    const auto second = cache.acquire(key_for(201, shape), shape); // evicts the first
    bool ok = expect(first.has_value() && second.has_value(), "both keys cache") &&
              expect(cache.stats().retired == 1 &&
                         tessera::test::path_texture::FakeTexture::live_count == baseline + 2,
                     "the evicted texture stays alive until the frame ends");
    cache.end_frame();
    ok = expect(cache.stats().retired == 0 &&
                    tessera::test::path_texture::FakeTexture::live_count == baseline + 1,
                "end_frame destroys the parked texture") &&
         ok;
    // Far past twice the budget: nothing is destroyed until a boundary.
    for (std::uint32_t id = 202; id < 206; ++id) {
        ok = expect(cache.acquire(key_for(id, shape), shape).has_value(), "churn") && ok;
    }
    ok = expect(cache.stats().retired == 4 &&
                    tessera::test::path_texture::FakeTexture::live_count == baseline + 5,
                "every texture evicted this frame stays alive") &&
         ok;
    cache.advance_frame(0);
    ok = expect(cache.stats().retired == 4, "the frame just submitted may sample them") && ok;
    // Its frame is still running behind the next one, which evicts one more.
    ok = expect(cache.acquire(key_for(206, shape), shape).has_value(), "churn") && ok;
    cache.advance_frame(1);
    ok = expect(cache.stats().retired == 5, "an older running frame keeps them") && ok;
    cache.advance_frame(1);
    ok = expect(cache.stats().retired == 1, "that frame finished, the next one's are kept") && ok;
    cache.advance_frame(0);
    ok = expect(cache.stats().retired == 0 &&
                    tessera::test::path_texture::FakeTexture::live_count == baseline + 1,
                "all finished, only the cached texture is left") &&
         ok;
    const auto last = cache.acquire(key_for(207, shape), shape);
    ok = expect(last.has_value() && cache.stats().retired == 1, "one more is parked") && ok;
    cache.invalidate_all();
    return expect(tessera::test::path_texture::FakeTexture::live_count == baseline,
                  "invalidate_all releases parked textures") &&
           ok;
}

} // namespace

int main() {
    return evicted_texture_outlives_the_frame() ? 0 : 1;
}

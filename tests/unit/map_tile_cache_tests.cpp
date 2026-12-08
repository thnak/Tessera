// SPDX-License-Identifier: MIT
//
// TileCache: byte budget, LRU order, replacement and rejection.

#include "tessera/ui/map/tile_cache.hpp"

#include <cstdio>

namespace {
int g_failures = 0;
void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

using namespace tessera::ui::map;

TilePixels tile(int size) {
    TilePixels p;
    p.size = size;
    p.rgba.assign(static_cast<std::size_t>(size) * size * 4U, 7);
    return p;
}

void evicts_least_recently_used() {
    TileCache cache(3 * 64 * 64 * 4);
    for (int x = 0; x < 3; ++x) {
        expect(cache.put({3, x, 0}, tile(64)), "put fits");
    }
    expect(cache.tile_count() == 3 && cache.bytes() == 3 * 64 * 64 * 4,
           "three tiles fill the budget");
    expect(cache.get({3, 0, 0}) != nullptr, "get touches tile 0");
    expect(cache.put({3, 3, 0}, tile(64)), "a fourth evicts");
    expect(!cache.contains({3, 1, 0}), "the least recently used tile (1) went");
    expect(cache.contains({3, 0, 0}) && cache.contains({3, 2, 0}) && cache.contains({3, 3, 0}),
           "touched and newer tiles stay");
    expect(cache.stats().evictions == 1 && cache.bytes() <= cache.max_bytes(),
           "counters and bound hold");
}

void peek_does_not_touch() {
    TileCache cache(2 * 64 * 64 * 4);
    (void)cache.put({1, 0, 0}, tile(64));
    (void)cache.put({1, 1, 0}, tile(64));
    (void)cache.peek({1, 0, 0});
    (void)cache.put({1, 0, 1}, tile(64));
    expect(!cache.contains({1, 0, 0}), "peek leaves the recency alone");
    expect(cache.stats().hits == 0, "peek is not counted");
}

void replacement_and_rejection() {
    TileCache cache(64 * 64 * 4);
    expect(cache.put({2, 0, 0}, tile(64)) && cache.put({2, 0, 0}, tile(64)),
           "replacing an entry works");
    expect(cache.tile_count() == 1 && cache.bytes() == 64 * 64 * 4,
           "replacement does not double count");
    expect(!cache.put({2, 1, 1}, tile(128)), "a tile bigger than the budget is rejected");
    expect(cache.stats().rejected == 1 && cache.contains({2, 0, 0}),
           "rejection keeps the cache intact");
    cache.clear();
    expect(cache.tile_count() == 0 && cache.bytes() == 0, "clear empties");
    expect(cache.get({2, 0, 0}) == nullptr && cache.stats().misses == 1, "a miss is counted");
}

void bounded_under_churn() {
    TileCache cache(10 * 64 * 64 * 4);
    for (int i = 0; i < 1000; ++i) {
        (void)cache.put({10, i, i % 7}, tile(64));
    }
    expect(cache.tile_count() == 10 && cache.bytes() == 10 * 64 * 64 * 4,
           "a long scroll stays at the budget");
}

} // namespace

int main() {
    evicts_least_recently_used();
    peek_does_not_touch();
    replacement_and_rejection();
    bounded_under_churn();
    if (g_failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::puts("map_tile_cache: ok");
    return 0;
}

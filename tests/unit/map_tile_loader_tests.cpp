// SPDX-License-Identifier: MIT
//
// TileLoader with a manual executor as the "network" and a CompletionQueue: bounded in-flight,
// cancellation, stale results, failure and retry, dropped posts, teardown. No threads, no wall
// clock.

#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/ui/map/procedural_tiles.hpp"
#include "tessera/ui/map/tile_loader.hpp"

#include <cmath>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
int g_failures = 0;
void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}
bool near(double a, double b, double tol = 1e-6) {
    return std::fabs(a - b) <= tol;
}

using namespace tessera::ui::map;
namespace rt = tessera::runtime;

std::vector<TileId> row(int z, int count, int y = 0) {
    std::vector<TileId> v;
    for (int x = 0; x < count; ++x) {
        v.push_back({z, x, y});
    }
    return v;
}

struct Rig {
    rt::ManualExecutor net;
    rt::CompletionQueue ui{64};
    TileCache cache{8U * 1024U * 1024U};
    ProceduralOptions options;
    std::unique_ptr<TileLoader> loader;
    explicit Rig(TileLoader::Config cfg = {}, ProceduralOptions o = {})
        : options(std::move(o)) {
        options.executor = &net;
        loader = std::make_unique<TileLoader>(procedural_source(), procedural_fetcher(options), ui,
                                              cache, cfg);
    }
    void settle() {
        while (!net.empty() || !ui.empty()) {
            net.run(100);
            ui.run(100);
        }
    }
};

void bounded_in_flight_and_completion() {
    TileLoader::Config cfg;
    cfg.max_in_flight = 2;
    Rig rig(cfg);
    int loaded_calls = 0;
    rig.loader->set_on_loaded([&] { ++loaded_calls; });
    const auto want = row(3, 5);
    rig.loader->request(want);
    expect(rig.loader->in_flight() == 2 && rig.loader->pending() == 3, "only max_in_flight start");
    expect(rig.net.size() == 2, "the fetcher was asked twice, nothing ran inline");
    rig.settle();
    expect(rig.cache.tile_count() == 5 && rig.loader->in_flight() == 0 &&
               rig.loader->pending() == 0,
           "completions free slots and the rest start");
    expect(rig.loader->stats().loaded == 5 && loaded_calls >= 1, "loaded count and callback");
    rig.loader->request(want);
    expect(rig.net.empty() && rig.loader->stats().started == 5, "cached tiles are not asked again");
}

void priority_order() {
    TileLoader::Config cfg;
    cfg.max_in_flight = 1;
    Rig rig(cfg);
    const auto want = row(4, 3);
    rig.loader->request(want);
    rig.settle();
    expect(rig.cache.contains(want[0]) && rig.cache.contains(want[2]), "all arrive");
}

void cancels_unwanted() {
    Rig rig;
    rig.loader->request(row(3, 4));
    expect(rig.loader->in_flight() == 4, "four in flight");
    rig.loader->request(row(3, 2, 1));
    expect(rig.loader->stats().cancelled == 4, "tiles that left the view are cancelled");
    rig.settle();
    expect(rig.cache.tile_count() == 2 && !rig.cache.contains({3, 0, 0}),
           "only the new wanted tiles land");
    expect(rig.net.stats().cancelled == 4, "the executor saw the cancellation token");
}

struct Held {
    std::vector<std::pair<TileRequest, TileFetchDone>> calls;
    TileFetcher fetcher() {
        return [this](const TileRequest& r, rt::CancellationToken, TileFetchDone d) {
            calls.emplace_back(r, std::move(d));
        };
    }
};

void stale_and_malformed_results() {
    rt::CompletionQueue ui(16);
    TileCache cache;
    Held held;
    TileLoader loader(procedural_source(), held.fetcher(), ui, cache);
    loader.request(row(2, 1));
    loader.request(row(2, 1, 1)); // cancels (2,0,0)
    expect(held.calls.size() == 2, "two fetches issued");
    held.calls[0].second({TileFetchStatus::Ok, render_procedural_tile({2, 0, 0})});
    ui.run(10);
    expect(!cache.contains({2, 0, 0}) && loader.stats().discarded == 1,
           "a result for a cancelled tile is discarded");
    TilePixels wrong;
    wrong.size = 8;
    wrong.rgba.assign(8 * 8 * 4, 0);
    held.calls[1].second({TileFetchStatus::Ok, wrong});
    ui.run(10);
    expect(!cache.contains({2, 0, 1}) && loader.stats().failed == 1,
           "a wrong-sized tile counts as failed");
}

void failure_and_retry() {
    rt::ManualClock clock(10.0);
    TileLoader::Config cfg;
    cfg.clock = &clock;
    cfg.retry_delay_seconds = 2.0;
    cfg.max_attempts = 2;
    int calls = 0;
    ProceduralOptions o;
    o.fail = [&](TileId) { return ++calls <= 2; };
    Rig rig(cfg, o);
    const auto want = row(3, 1);
    rig.loader->request(want);
    rig.settle();
    expect(rig.loader->stats().failed == 1 && !rig.cache.contains(want[0]),
           "the first attempt fails");
    expect(rig.loader->next_retry_time().has_value() && near(*rig.loader->next_retry_time(), 12.0),
           "the retry deadline is reported for the host to wake on");
    rig.loader->request(want);
    expect(rig.net.empty(), "no retry before the deadline");
    clock.advance(2.5);
    rig.loader->request(want);
    rig.settle();
    expect(rig.loader->stats().failed == 2 && !rig.loader->next_retry_time().has_value(),
           "second failure exhausts max_attempts");
    clock.advance(10.0);
    rig.loader->request(want);
    expect(rig.net.empty(), "an exhausted tile is left alone");
    rig.loader->retry_failed();
    rig.settle();
    expect(rig.cache.contains(want[0]), "retry_failed() asks again and the tile loads");
}

void without_clock_failures_stick() {
    ProceduralOptions o;
    o.fail = [](TileId) { return true; };
    Rig rig({}, o);
    rig.loader->request(row(2, 1));
    rig.settle();
    rig.loader->request(row(2, 1));
    expect(rig.net.empty() && rig.loader->stats().started == 1,
           "no automatic retry without a clock");
}

void dropped_post_is_recovered() {
    rt::CompletionQueue ui(1);
    TileCache cache;
    Held held;
    TileLoader loader(procedural_source(), held.fetcher(), ui, cache);
    expect(ui.post(rt::CompletionPriority::Visible, [] {}), "fill the queue");
    loader.request(row(2, 1));
    held.calls[0].second({TileFetchStatus::Ok, render_procedural_tile({2, 0, 0})});
    expect(ui.stats().dropped == 1, "the loader's post was dropped");
    ui.run(10);
    expect(!cache.contains({2, 0, 0}), "nothing applied yet");
    loader.request(row(2, 1));
    expect(cache.contains({2, 0, 0}), "the next request() recovers the result");
}

void throwing_fetcher() {
    rt::CompletionQueue ui(8);
    TileCache cache;
    TileLoader loader(
        procedural_source(),
        [](const TileRequest&, rt::CancellationToken, TileFetchDone) {
            throw std::runtime_error("boom");
        },
        ui, cache);
    loader.request(row(2, 1));
    (void)loader.poll();
    expect(loader.stats().failed == 1 && loader.in_flight() == 0,
           "a throwing fetcher is a failed tile");
}

void teardown_is_safe() {
    rt::ManualExecutor net;
    rt::CompletionQueue ui(16);
    TileCache cache;
    ProceduralOptions o;
    o.executor = &net;
    {
        TileLoader loader(procedural_source(), procedural_fetcher(o), ui, cache);
        loader.request(row(3, 3));
        net.run(1);
    }
    net.run(10);
    ui.run(10);
    expect(cache.tile_count() == 0, "late completions after the loader died touch nothing");
}

} // namespace

int main() {
    bounded_in_flight_and_completion();
    priority_order();
    cancels_unwanted();
    stale_and_malformed_results();
    failure_and_retry();
    without_clock_failures_stick();
    dropped_post_is_recovered();
    throwing_fetcher();
    teardown_is_safe();
    if (g_failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::puts("map_tile_loader: ok");
    return 0;
}

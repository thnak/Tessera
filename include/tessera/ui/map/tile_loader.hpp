// SPDX-License-Identifier: MIT

// Async tile loading (docs/design/map-component.md section 5). The loader never blocks: it asks the
// user's TileFetcher to start work, bounds how many requests are in flight, cancels the ones the
// view no longer wants, and moves every result onto the UI thread through the framework's
// CompletionQueue before it touches the cache. A fetcher may complete on any thread; a result
// whose post was dropped (queue full) is still recovered by the next request() or poll(). UI
// thread only, except for the done callbacks it hands out.

#pragma once

#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/ui/map/tile_cache.hpp"
#include "tessera/ui/map/tile_source.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace tessera::ui::map {

class TileLoader {
public:
    struct Config {
        std::size_t max_in_flight = 6;
        // A tile that failed is retried up to this many attempts in total.
        unsigned max_attempts = 3;
        // With a clock a failed tile is retried after this delay (see next_retry_time()); without
        // one it stays failed until retry_failed().
        double retry_delay_seconds = 2.0;
        const runtime::Clock* clock = nullptr;
        // The wanted list is truncated to this many tiles.
        std::size_t max_wanted = 512;
    };

    struct Stats {
        std::uint64_t started = 0;
        std::uint64_t loaded = 0;
        std::uint64_t failed = 0;
        std::uint64_t cancelled = 0;
        std::uint64_t discarded = 0; // stale, unknown or malformed results
    };

    // (Two constructors rather than a default argument: GCC cannot default a nested type whose
    // members have initializers inside the enclosing class.)
    TileLoader(TileSource source, TileFetcher fetcher, runtime::CompletionQueue& completions,
               TileCache& cache);
    TileLoader(TileSource source, TileFetcher fetcher, runtime::CompletionQueue& completions,
               TileCache& cache, Config config);
    ~TileLoader();
    TileLoader(const TileLoader&) = delete;
    TileLoader& operator=(const TileLoader&) = delete;

    [[nodiscard]] const TileSource& source() const noexcept {
        return source_;
    }

    // Runs on the UI thread after a poll() put at least one tile in the cache.
    void set_on_loaded(std::function<void()> callback) {
        on_loaded_ = std::move(callback);
    }

    // The tiles the view wants, most important first. Tiles already cached are skipped, in-flight
    // ones not in the list are cancelled, and new fetches start up to max_in_flight.
    void request(std::span<const TileId> wanted);
    // Applies finished results; returns how many were applied to the cache or failure table.
    std::size_t poll();
    // Forgets every failure so the wanted tiles are asked again.
    void retry_failed();

    [[nodiscard]] std::size_t in_flight() const noexcept {
        return in_flight_.size();
    }
    // Wanted tiles that are neither cached nor in flight (waiting for a slot or a retry).
    [[nodiscard]] std::size_t pending() const;
    [[nodiscard]] std::optional<double> next_retry_time() const;
    [[nodiscard]] const Stats& stats() const noexcept {
        return stats_;
    }

private:
    struct Shared;
    struct Result;
    struct InFlight {
        std::uint64_t serial = 0;
        TileId id;
        runtime::CancellationSource cancel;
    };
    struct Failure {
        unsigned attempts = 0;
        double retry_at = 0.0;
    };

    void pump();
    void start(TileId id);
    void apply(Result& result);
    [[nodiscard]] bool may_start(TileId id, const Failure** failure = nullptr) const;
    [[nodiscard]] double now() const;

    TileSource source_;
    TileFetcher fetcher_;
    runtime::CompletionQueue* completions_;
    TileCache* cache_;
    Config config_;
    std::function<void()> on_loaded_;
    std::shared_ptr<Shared> shared_;
    std::vector<TileId> wanted_;
    std::unordered_map<std::uint64_t, InFlight> in_flight_;
    std::unordered_map<std::uint64_t, Failure> failed_;
    std::uint64_t next_serial_ = 1;
    Stats stats_;
};

} // namespace tessera::ui::map

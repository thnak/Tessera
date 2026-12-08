// SPDX-License-Identifier: MIT

#include "tessera/ui/map/tile_loader.hpp"

#include <algorithm>
#include <mutex>
#include <unordered_set>
#include <utility>

namespace tessera::ui::map {

struct TileLoader::Result {
    std::uint64_t key = 0;
    std::uint64_t serial = 0;
    TileId id;
    TileFetchResult fetched;
};

struct TileLoader::Shared {
    std::mutex mutex;
    std::vector<Result> inbox;
    TileLoader* owner = nullptr;
};

TileLoader::TileLoader(TileSource source, TileFetcher fetcher,
                       runtime::CompletionQueue& completions, TileCache& cache)
    : TileLoader(std::move(source), std::move(fetcher), completions, cache, Config{}) {}

TileLoader::TileLoader(TileSource source, TileFetcher fetcher,
                       runtime::CompletionQueue& completions, TileCache& cache, Config config)
    : source_(std::move(source)),
      fetcher_(std::move(fetcher)),
      completions_(&completions),
      cache_(&cache),
      config_(config),
      shared_(std::make_shared<Shared>()) {
    shared_->owner = this;
    config_.max_in_flight = std::max<std::size_t>(config_.max_in_flight, 1);
}

TileLoader::~TileLoader() {
    {
        const std::lock_guard lock(shared_->mutex);
        shared_->owner = nullptr;
        shared_->inbox.clear();
    }
    for (auto& [key, flight] : in_flight_) {
        flight.cancel.cancel(runtime::CancelReason::Shutdown);
    }
}

double TileLoader::now() const {
    return config_.clock != nullptr ? config_.clock->now_seconds() : 0.0;
}

bool TileLoader::may_start(TileId id, const Failure** failure) const {
    const std::uint64_t key = tile_key(id);
    if (cache_->contains(id) || in_flight_.contains(key)) {
        return false;
    }
    const auto it = failed_.find(key);
    if (it == failed_.end()) {
        return true;
    }
    if (failure != nullptr) {
        *failure = &it->second;
    }
    if (config_.clock == nullptr || it->second.attempts >= config_.max_attempts) {
        return false;
    }
    return now() >= it->second.retry_at;
}

void TileLoader::request(std::span<const TileId> wanted) {
    poll();
    const std::size_t count = std::min(wanted.size(), config_.max_wanted);
    wanted_.assign(wanted.begin(), wanted.begin() + static_cast<std::ptrdiff_t>(count));
    std::unordered_set<std::uint64_t> keep;
    keep.reserve(count);
    for (const TileId id : wanted_) {
        keep.insert(tile_key(id));
    }
    for (auto it = in_flight_.begin(); it != in_flight_.end();) {
        if (keep.contains(it->first)) {
            ++it;
            continue;
        }
        it->second.cancel.cancel();
        ++stats_.cancelled;
        it = in_flight_.erase(it);
    }
    pump();
}

void TileLoader::pump() {
    for (const TileId id : wanted_) {
        if (in_flight_.size() >= config_.max_in_flight) {
            break;
        }
        if (may_start(id)) {
            start(id);
        }
    }
}

void TileLoader::start(TileId id) {
    const std::uint64_t key = tile_key(id);
    const std::uint64_t serial = next_serial_++;
    InFlight& flight = in_flight_[key];
    flight.serial = serial;
    flight.id = id;
    ++stats_.started;
    const TileRequest request{id, source_.expand(id), source_.tile_size};
    auto shared = shared_;
    auto* completions = completions_;
    TileFetchDone done = [shared, completions, key, serial, id](TileFetchResult fetched) {
        {
            const std::lock_guard lock(shared->mutex);
            shared->inbox.push_back(Result{key, serial, id, std::move(fetched)});
        }
        // Best effort: a dropped post is recovered by the next request() or poll().
        (void)completions->post(runtime::CompletionPriority::Visible, [shared] {
            TileLoader* owner = nullptr;
            {
                const std::lock_guard lock(shared->mutex);
                owner = shared->owner;
            }
            if (owner != nullptr) {
                owner->poll();
            }
        });
    };
    try {
        fetcher_(request, flight.cancel.token(), std::move(done));
    } catch (...) {
        // A throwing fetcher is a failed tile, never a crash (exceptions stop at the boundary).
        const std::lock_guard lock(shared_->mutex);
        shared_->inbox.push_back(Result{key, serial, id, TileFetchResult{}});
    }
}

std::size_t TileLoader::poll() {
    std::vector<Result> batch;
    {
        const std::lock_guard lock(shared_->mutex);
        batch.swap(shared_->inbox);
    }
    std::size_t applied = 0;
    bool loaded_any = false;
    for (Result& result : batch) {
        const auto it = in_flight_.find(result.key);
        if (it == in_flight_.end() || it->second.serial != result.serial) {
            ++stats_.discarded;
            continue;
        }
        in_flight_.erase(it);
        ++applied;
        const bool ok = result.fetched.status == TileFetchStatus::Ok &&
                        result.fetched.pixels.valid_for(source_.tile_size);
        if (ok && cache_->put(result.id, std::move(result.fetched.pixels))) {
            failed_.erase(result.key);
            ++stats_.loaded;
            loaded_any = true;
        } else if (result.fetched.status == TileFetchStatus::Cancelled) {
            ++stats_.cancelled;
        } else {
            if (ok) {
                ++stats_.discarded; // too big for the cache budget: do not refetch it forever
            }
            Failure& failure = failed_[result.key];
            ++failure.attempts;
            failure.retry_at = now() + config_.retry_delay_seconds;
            ++stats_.failed;
        }
    }
    if (applied != 0) {
        pump();
    }
    if (loaded_any && on_loaded_) {
        on_loaded_();
    }
    return applied;
}

void TileLoader::retry_failed() {
    failed_.clear();
    pump();
}

std::size_t TileLoader::pending() const {
    std::size_t n = 0;
    for (const TileId id : wanted_) {
        if (!cache_->contains(id) && !in_flight_.contains(tile_key(id))) {
            ++n;
        }
    }
    return n;
}

std::optional<double> TileLoader::next_retry_time() const {
    if (config_.clock == nullptr) {
        return std::nullopt;
    }
    std::optional<double> soonest;
    for (const TileId id : wanted_) {
        const auto it = failed_.find(tile_key(id));
        if (it == failed_.end() || it->second.attempts >= config_.max_attempts ||
            in_flight_.contains(tile_key(id))) {
            continue;
        }
        if (!soonest || it->second.retry_at < *soonest) {
            soonest = it->second.retry_at;
        }
    }
    return soonest;
}

} // namespace tessera::ui::map

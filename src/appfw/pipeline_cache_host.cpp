// SPDX-License-Identifier: MIT

#include "tessera/appfw/pipeline_cache_host.hpp"

#include <utility>

namespace tessera::appfw {

PipelineCacheHost::PipelineCacheHost(CacheStore& store, tessera::rendering::rhi::Device& device,
                                     PipelineCacheContext context)
    : store_(&store),
      device_(&device),
      context_(std::move(context)) {}

PipelineCacheHost::~PipelineCacheHost() = default;

bool PipelineCacheHost::start_load() {
    if (load_state_ != LoadState::Idle) {
        return false;
    }
    load_state_ = LoadState::Pending;
    ++counters_.load_scheduled;
    // Rebuild the index first so entries from earlier launches are attributed to the pipelines
    // kind and the per-kind budget is enforced alongside the outstanding read. The scan and the
    // get share the background FIFO, so the scan always runs first. A refused scan is harmless:
    // `get` reads by name whether or not the index knows the entry yet.
    (void)store_->scan(load_cancel_.token(), {});
    const bool scheduled =
        pipeline_cache_load(*store_, *device_, context_, load_cancel_.token(),
                            [this](PipelineCacheLoadOutcome outcome) { on_load(outcome); });
    if (!scheduled) {
        // Nothing was posted (the executor refused or the token was already cancelled): report the
        // cold path now instead of leaving a completion that will never run.
        load_state_ = LoadState::Done;
        ++counters_.load_failed;
    }
    return scheduled;
}

void PipelineCacheHost::on_load(PipelineCacheLoadOutcome outcome) {
    load_state_ = LoadState::Done;
    switch (outcome) {
    case PipelineCacheLoadOutcome::Hit:
        ++counters_.load_hit;
        break;
    case PipelineCacheLoadOutcome::Miss:
        ++counters_.load_miss;
        break;
    case PipelineCacheLoadOutcome::Corrupt:
        ++counters_.load_corrupt;
        break;
    case PipelineCacheLoadOutcome::DeviceRejected:
        ++counters_.load_rejected;
        break;
    case PipelineCacheLoadOutcome::Failed:
        ++counters_.load_failed;
        break;
    }
    if (auto callback = std::exchange(load_finished_callback_, {})) {
        callback();
    }
}

void PipelineCacheHost::when_load_finished(std::function<void()> callback) {
    if (load_state_ == LoadState::Pending) {
        load_finished_callback_ = std::move(callback);
        return;
    }
    if (callback) {
        callback();
    }
}

bool PipelineCacheHost::write_back() {
    if (write_state_ != WriteState::Idle) {
        return false;
    }
    write_state_ = WriteState::Pending;
    const bool scheduled = pipeline_cache_store(*store_, *device_, context_, write_cancel_.token(),
                                                [this](bool stored) {
                                                    write_state_ = WriteState::Done;
                                                    if (stored) {
                                                        ++counters_.write_stored;
                                                    } else {
                                                        ++counters_.write_refused;
                                                    }
                                                });
    if (!scheduled) {
        // No serialized blob (a fresh cold cache, or a backend without one) or the store refused
        // the put: the write is done with nothing to persist.
        write_state_ = WriteState::Done;
        ++counters_.write_refused;
        return false;
    }
    ++counters_.write_scheduled;
    return true;
}

void PipelineCacheHost::cancel_load() {
    if (load_state_ == LoadState::Pending) {
        // The store's read observes the token through the cancellable HAL path; a completion that
        // still arrives reports `Failed` and is ignored by anything downstream. The read no longer
        // counts as outstanding work for the caller.
        load_finished_callback_ = {};
        load_cancel_.cancel(runtime::CancelReason::Shutdown);
        load_state_ = LoadState::Done;
    }
}

void PipelineCacheHost::shutdown() {
    cancel_load();
    if (write_state_ == WriteState::Idle) {
        (void)write_back();
    }
}

std::size_t PipelineCacheHost::pending() const noexcept {
    return (load_state_ == LoadState::Pending ? 1U : 0U) +
           (write_state_ == WriteState::Pending ? 1U : 0U);
}

} // namespace tessera::appfw

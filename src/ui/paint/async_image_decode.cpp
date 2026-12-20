// SPDX-License-Identifier: MIT

#include "tessera/rendering/image/image_decoder_registry.hpp"
#include "tessera/ui/paint/async_image_decode.hpp"

#include <deque>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tessera::ui::paint {
namespace {

// The decode request identity: the same content hash and target the decode cache keys on. A
// different target is a different request even for one image, so a resize does not join a decode
// that would be reduced to the old size.
struct DecodeKey {
    std::uint64_t hash = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;

    [[nodiscard]] bool operator==(const DecodeKey&) const noexcept = default;
};

struct DecodeKeyHash {
    [[nodiscard]] std::size_t operator()(const DecodeKey& key) const noexcept {
        std::uint64_t hash = key.hash;
        hash ^= (static_cast<std::uint64_t>(key.width) << 32 | key.height) * 0x9E3779B97F4A7C15ULL;
        return static_cast<std::size_t>(hash ^ (hash >> 29));
    }
};

[[nodiscard]] DecodeKey decode_key(std::uint64_t hash,
                                   rendering::image::DecodeTarget target) noexcept {
    return DecodeKey{hash, target.original() ? 0U : target.width,
                     target.original() ? 0U : target.height};
}

} // namespace

struct AsyncImageDecoder::State {
    struct Request {
        DecodeKey key;
        std::vector<std::uint8_t> bytes;
        rendering::image::ImageLimits limits;
        rendering::image::DecodeTarget target;
        rendering::image::DecodeDiskPolicy disk_policy;
        std::uint64_t id = 0;
        // Written by the worker, read by the completion (the completion queue orders them).
        std::shared_ptr<const rendering::image::DecodedImage> image;
        rendering::image::ImageError error = rendering::image::ImageError::malformed;
    };

    State(runtime::IoTaskExecutor& executor_, rendering::image::ImageDecodeCache& cache_,
          Config config_, std::function<void()> wake_)
        : executor(&executor_),
          cache(&cache_),
          config(config_),
          wake(std::move(wake_)) {
        if (config.max_pending == 0) {
            config.max_pending = 1;
        }
    }

    void notify() noexcept {
        if (!wake) {
            return;
        }
        try {
            wake();
        } catch (...) {
            // A wake callback is host code; diagnostics must never unwind the completion drain.
        }
    }

    void finish(const std::shared_ptr<Request>& request) {
        const auto found = pending.find(request->key);
        // A cancelled request (pending cleared) or a stale one from an older request id for the
        // same key must not apply over the live request.
        if (found == pending.end() || found->second != request->id) {
            return;
        }
        pending.erase(found);
        if (request->image != nullptr) {
            cache->store(request->image, request->target, request->limits, request->disk_policy);
            ++counts.decoded;
        } else {
            ++counts.failed;
            // A failure is a pure function of the bytes and target, so remember it; a repaint must
            // not decode the same corrupt bytes again. Cancellation is not remembered.
            if (config.max_failures > 0 &&
                request->error != rendering::image::ImageError::cancelled &&
                failures.find(request->key) == failures.end()) {
                if (failure_order.size() >= config.max_failures) {
                    failures.erase(failure_order.front());
                    failure_order.pop_front();
                }
                failures.emplace(request->key, request->error);
                failure_order.push_back(request->key);
            }
        }
        notify();
    }

    runtime::IoTaskExecutor* executor = nullptr;
    rendering::image::ImageDecodeCache* cache = nullptr;
    Config config;
    std::function<void()> wake;
    runtime::CancellationSource cancel;
    // UI-thread only: key -> request id of the queued/running decode.
    std::unordered_map<DecodeKey, std::uint64_t, DecodeKeyHash> pending;
    // Bounded negative cache of deterministic failures, oldest evicted first.
    std::unordered_map<DecodeKey, rendering::image::ImageError, DecodeKeyHash> failures;
    std::deque<DecodeKey> failure_order;
    std::uint64_t next_id = 0;
    bool cancelled = false;
    Stats counts;
};

AsyncImageDecoder::AsyncImageDecoder(runtime::IoTaskExecutor& executor,
                                     rendering::image::ImageDecodeCache& cache, Config config,
                                     std::function<void()> wake)
    : state_(std::make_shared<State>(executor, cache, config, std::move(wake))) {}

AsyncImageDecoder::~AsyncImageDecoder() {
    cancel();
}

ImageDecodeResult AsyncImageDecoder::request(std::span<const std::uint8_t> bytes,
                                             rendering::image::ImageLimits limits,
                                             rendering::image::DecodeTarget target,
                                             rendering::image::DecodeDiskPolicy disk_policy) {
    State& state = *state_;
    if (state.cancelled) {
        ++state.counts.rejected;
        return ImageDecodeResult{ImageDecodeState::rejected, nullptr,
                                 rendering::image::ImageError::cancelled};
    }
    const std::uint64_t hash = rendering::image::image_content_hash(bytes);
    rendering::image::DecodeLookup cached = state.cache->lookup(bytes, limits, target);
    if (cached.hit()) {
        ++state.counts.hits;
        return ImageDecodeResult{ImageDecodeState::ready, std::move(cached.image),
                                 rendering::image::ImageError::malformed};
    }
    if (cached.error.has_value()) {
        return ImageDecodeResult{ImageDecodeState::failed, nullptr, *cached.error};
    }
    // The disk tier is opportunistic: a read may land and make the next frame a hit, but this one
    // still posts the cold decode below.
    state.cache->prefetch(bytes, limits, target, disk_policy);

    const DecodeKey key = decode_key(hash, target);
    if (const auto failure = state.failures.find(key); failure != state.failures.end()) {
        return ImageDecodeResult{ImageDecodeState::failed, nullptr, failure->second};
    }
    if (state.pending.find(key) != state.pending.end()) {
        return ImageDecodeResult{ImageDecodeState::pending, nullptr,
                                 rendering::image::ImageError::malformed};
    }
    if (state.pending.size() >= state.config.max_pending) {
        ++state.counts.rejected;
        return ImageDecodeResult{ImageDecodeState::rejected, nullptr,
                                 rendering::image::ImageError::malformed};
    }

    auto request = std::make_shared<State::Request>();
    request->key = key;
    request->bytes.assign(bytes.begin(), bytes.end());
    request->limits = limits;
    request->target = target;
    request->disk_policy = disk_policy;
    request->id = ++state.next_id;

    const std::uint64_t id = request->id;
    state.pending.emplace(key, id);
    ++state.counts.submitted;

    std::weak_ptr<State> weak = state_;
    runtime::CancellationToken token = state.cancel.token();
    runtime::IoTask task;
    task.lane = runtime::IoLane::Background;
    task.work = [request, token]() {
        if (token.cancelled()) {
            request->error = rendering::image::ImageError::cancelled;
            return;
        }
        auto decoded = rendering::image::builtin_image_decoder_registry().decode(
            std::span<const std::uint8_t>(request->bytes), request->limits, request->target, token);
        if (!decoded.has_value()) {
            request->error = decoded.error();
            return;
        }
        decoded->content_hash = rendering::image::image_content_hash(request->bytes);
        request->image =
            std::make_shared<const rendering::image::DecodedImage>(std::move(*decoded));
    };
    task.completion = [weak, request]() {
        if (const std::shared_ptr<State> live = weak.lock()) {
            live->finish(request);
        }
        // The decoder is gone: the sink, cache and wake callback are not touched.
    };
    if (!state.executor->post(std::move(task))) {
        state.pending.erase(key);
        ++state.counts.rejected;
        return ImageDecodeResult{ImageDecodeState::rejected, nullptr,
                                 rendering::image::ImageError::malformed};
    }
    return ImageDecodeResult{ImageDecodeState::pending, nullptr,
                             rendering::image::ImageError::malformed};
}

void AsyncImageDecoder::cancel() noexcept {
    if (state_ == nullptr) {
        return;
    }
    State& state = *state_;
    if (state.cancelled) {
        return;
    }
    state.cancelled = true;
    state.cancel.cancel(runtime::CancelReason::Shutdown);
    state.counts.cancelled += state.pending.size();
    state.pending.clear();
}

AsyncImageDecoder::Stats AsyncImageDecoder::stats() const {
    Stats out = state_->counts;
    out.pending = state_->pending.size();
    return out;
}

} // namespace tessera::ui::paint

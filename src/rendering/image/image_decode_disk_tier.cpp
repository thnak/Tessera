// SPDX-License-Identifier: MIT

#include "image_decode_disk_entry.hpp"
#include "tessera/rendering/image/image_decode_disk_tier.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/io_task_executor.hpp"

#include <cstdint>
#include <deque>
#include <expected>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>

namespace tessera::rendering::image {
namespace {

constexpr std::uint64_t kFnvOffset = 1469598103934665603ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

void hash_bytes(std::uint64_t& hash, const void* data, std::size_t size) {
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    for (std::size_t index = 0; index < size; ++index) {
        hash = (hash ^ bytes[index]) * kFnvPrime;
    }
}

void hash_u32(std::uint64_t& hash, std::uint32_t value) {
    const std::uint8_t bytes[4] = {static_cast<std::uint8_t>(value & 0xFFU),
                                   static_cast<std::uint8_t>((value >> 8U) & 0xFFU),
                                   static_cast<std::uint8_t>((value >> 16U) & 0xFFU),
                                   static_cast<std::uint8_t>((value >> 24U) & 0xFFU)};
    hash_bytes(hash, bytes, sizeof(bytes));
}

void hash_u64(std::uint64_t& hash, std::uint64_t value) {
    hash_u32(hash, static_cast<std::uint32_t>(value & 0xFFFFFFFFULL));
    hash_u32(hash, static_cast<std::uint32_t>(value >> 32U));
}

[[nodiscard]] std::string hex64(std::uint64_t value) {
    constexpr char kHex[] = "0123456789abcdef";
    std::string text(16, '0');
    for (int index = 15; index >= 0; --index) {
        text[static_cast<std::size_t>(index)] = kHex[value & 0xFU];
        value >>= 4U;
    }
    return text;
}

[[nodiscard]] bool usable_limits(const ImageLimits& limits) noexcept {
    return limits.max_input_bytes != 0 && limits.max_width != 0 && limits.max_height != 0 &&
           limits.max_pixels != 0;
}

} // namespace

appfw::CacheKindConfig decoded_image_kind_config(std::size_t max_bytes, std::size_t max_entries,
                                                 std::size_t max_entry_bytes) {
    return appfw::CacheKindConfig{std::string(kDecodedImageKind), max_bytes, max_entries,
                                  max_entry_bytes};
}

std::string decoded_image_entry_name(std::uint64_t content_hash, ImageLimits limits,
                                     DecodeTarget target, std::uint32_t format_version) {
    std::uint64_t fingerprint = kFnvOffset;
    hash_u32(fingerprint, format_version);
    hash_u32(fingerprint, target.original() ? 0U : target.width);
    hash_u32(fingerprint, target.original() ? 0U : target.height);
    hash_u64(fingerprint, static_cast<std::uint64_t>(limits.max_input_bytes));
    hash_u32(fingerprint, limits.max_width);
    hash_u32(fingerprint, limits.max_height);
    hash_u32(fingerprint, limits.max_pixels);
    hash_u32(fingerprint, limits.max_frames);
    hash_u64(fingerprint, static_cast<std::uint64_t>(limits.max_sequence_bytes));
    return "decoded-" + hex64(content_hash) + "-" + hex64(fingerprint);
}

struct ImageDecodeDiskTier::State {
    State(appfw::CacheStore& store_, runtime::IoTaskExecutor& executor_,
          ImageDecodeDiskTierConfig config_)
        : store(&store_),
          executor(&executor_),
          config(std::move(config_)) {}

    [[nodiscard]] bool refuses_submission() const noexcept {
        return cancel.token().cancelled();
    }

    void remember_miss(const std::string& name) {
        if (config.max_negative_entries == 0 || !negative.insert(name).second) {
            return;
        }
        negative_order.push_back(name);
        if (negative_order.size() > config.max_negative_entries) {
            negative.erase(negative_order.front());
            negative_order.pop_front();
        }
    }

    void notify() noexcept {
        if (!config.wake) {
            return;
        }
        try {
            config.wake();
        } catch (...) {
            // A wake callback is host code; a diagnostics call must never unwind the drain.
        }
    }

    appfw::CacheStore* store = nullptr;
    runtime::IoTaskExecutor* executor = nullptr;
    ImageDecodeDiskTierConfig config;
    runtime::CancellationSource cancel;
    // UI-thread only. A read in flight or known-missing is not posted again until it is resolved.
    std::unordered_set<std::string> in_flight;
    std::unordered_set<std::string> negative;
    std::deque<std::string> negative_order;
    Stats counts;
};

ImageDecodeDiskTier::ImageDecodeDiskTier(appfw::CacheStore& store,
                                         runtime::IoTaskExecutor& executor,
                                         ImageDecodeDiskTierConfig config)
    : state_(std::make_shared<State>(store, executor, std::move(config))) {}

ImageDecodeDiskTier::~ImageDecodeDiskTier() {
    cancel();
}

void ImageDecodeDiskTier::on_decode_miss(std::span<const std::uint8_t> bytes, ImageLimits limits,
                                         DecodeTarget target, ImageDecodeCache& cache,
                                         DecodeDiskPolicy policy) {
    if (state_ == nullptr || policy.refuses_write() || bytes.empty() || !usable_limits(limits) ||
        bytes.size() > limits.max_input_bytes) {
        return;
    }
    State& state = *state_;
    if (state.refuses_submission()) {
        return;
    }
    const std::uint64_t hash = image_content_hash(bytes);
    const std::string name =
        decoded_image_entry_name(hash, limits, target, state.config.format_version);
    if (state.in_flight.find(name) != state.in_flight.end() ||
        state.negative.find(name) != state.negative.end()) {
        return;
    }

    // Mark the read in flight before posting: a worker can complete it as soon as it is queued.
    state.in_flight.insert(name);
    std::weak_ptr<State> weak = state_;
    ImageDecodeCache* cache_ptr = &cache;
    const bool posted = state.store->get(
        std::string(kDecodedImageKind), name, state.cancel.token(),
        [weak, name, hash, limits, target,
         cache_ptr](std::expected<appfw::StoredValue, appfw::StorageError> result) {
            const std::shared_ptr<State> live = weak.lock();
            if (live == nullptr) {
                return;
            }
            live->in_flight.erase(name);
            if (!result.has_value()) {
                switch (result.error().code) {
                case appfw::StorageErrorCode::Cancelled:
                    ++live->counts.cancelled;
                    break;
                case appfw::StorageErrorCode::Corrupted:
                    // The store already removed the bad file; the cold path already ran.
                    ++live->counts.dropped;
                    live->remember_miss(name);
                    break;
                case appfw::StorageErrorCode::NotFound:
                    ++live->counts.misses;
                    live->remember_miss(name);
                    break;
                default:
                    ++live->counts.misses;
                    break;
                }
                return;
            }
            const disk_detail::EntryExpectation expectation{hash, limits, target,
                                                            live->config.format_version};
            std::optional<DecodedImage> image =
                disk_detail::decode_entry(result->data, expectation);
            if (!image.has_value()) {
                // A valid outer envelope holding the wrong decode: drop it so it cannot be read
                // again, then let the next request take the cold path.
                ++live->counts.dropped;
                live->remember_miss(name);
                (void)live->store->remove(std::string(kDecodedImageKind), name, {}, {});
                return;
            }
            ++live->counts.hits;
            cache_ptr->store_loaded(std::make_shared<const DecodedImage>(std::move(*image)), target,
                                    limits);
            live->notify();
        });
    if (!posted) {
        state.in_flight.erase(name);
        return;
    }
    ++state.counts.loads;
}

void ImageDecodeDiskTier::on_decode_stored(std::shared_ptr<const DecodedImage> image,
                                           ImageLimits limits, DecodeTarget target,
                                           DecodeDiskPolicy policy) {
    (void)persist(std::move(image), target, limits, policy);
}

bool ImageDecodeDiskTier::persist(std::shared_ptr<const DecodedImage> image, DecodeTarget target,
                                  ImageLimits limits, DecodeDiskPolicy policy) {
    if (state_ == nullptr || image == nullptr || image->content_hash == 0) {
        return false;
    }
    State& state = *state_;
    if (policy.refuses_write()) {
        // The store refuses this too; keeping the raster off the disk is the caller-visible rule.
        ++state.counts.privacy_refused;
        return false;
    }
    if (state.refuses_submission()) {
        return false;
    }
    // Serialize on the I/O lane, not on the caller (typically a decode completion or a paint miss):
    // the raster copy is the expensive part of a write and must not stall the UI thread. The
    // worker only writes `submitted`; the counters are UI-thread state and are updated in the
    // completion, which the executor orders after the work.
    struct Ticket {
        bool submitted = false;
    };
    auto ticket = std::make_shared<Ticket>();
    std::weak_ptr<State> weak = state_;
    runtime::IoTask task;
    task.lane = runtime::IoLane::Background;
    task.work = [weak, ticket, image = std::move(image), target, limits, policy] {
        const std::shared_ptr<State> live = weak.lock();
        if (live == nullptr || live->refuses_submission()) {
            return;
        }
        const std::string name = decoded_image_entry_name(image->content_hash, limits, target,
                                                          live->config.format_version);
        std::string payload =
            disk_detail::encode_entry(*image, target, live->config.format_version);
        ticket->submitted = live->store->put(
            std::string(kDecodedImageKind), name, std::move(payload), live->cancel.token(),
            [weak](std::expected<void, appfw::StorageError> result) {
                const std::shared_ptr<State> owner = weak.lock();
                if (owner == nullptr) {
                    return;
                }
                if (result.has_value()) {
                    ++owner->counts.writes;
                } else {
                    ++owner->counts.write_failures;
                }
            },
            appfw::CacheWritePolicy{policy.no_store, policy.app_sensitive});
    };
    task.completion = [weak, ticket] {
        const std::shared_ptr<State> live = weak.lock();
        if (live != nullptr && !ticket->submitted) {
            ++live->counts.write_failures;
        }
    };
    if (!state.executor->post(std::move(task))) {
        ++state.counts.write_failures;
        return false;
    }
    return true;
}

void ImageDecodeDiskTier::cancel() noexcept {
    if (state_ == nullptr) {
        return;
    }
    state_->cancel.cancel(runtime::CancelReason::Shutdown);
}

ImageDecodeDiskTier::Stats ImageDecodeDiskTier::stats() const {
    Stats result = state_->counts;
    result.in_flight = state_->in_flight.size();
    return result;
}

} // namespace tessera::rendering::image

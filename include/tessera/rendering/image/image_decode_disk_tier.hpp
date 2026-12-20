// SPDX-License-Identifier: MIT
//
// The decoded-image disk tier behind `ImageDecodeCache` (ADR-145 decision 2, issue #1860).
//
// An image decoded once is written as an RGBA8 entry into the shared `CacheStore`'s
// `decoded-images` kind; a later launch reads it back on the store's background I/O lane and
// inserts it in the in-memory cache, so the same image is not decoded again. It is an **opt-in
// adapter**: the app/image host constructs it with the store it already owns and moves it into the
// image stack; nothing on the default path links or enables it, so default behavior and the
// rendered goldens are unchanged.
//
// Key: the content hash of the encoded bytes, the decode target (already a size bucket), the decode
// limits and a format/fingerprint version. A changed asset, target bucket, limits or framework
// bump is therefore a miss that falls back to the cold decode.
//
// Async only: `ImageDecodeCache::acquire()`/`prefetch()` post a read and continue; a completion
// validates the entry and calls `ImageDecodeCache::store_loaded()` exactly as if the image had been
// decoded. A missing, corrupt or mismatched entry is removed and never reaches a frame. Startup
// never waits for this tier.
//
// Privacy (ADR-145): a `Cache-Control: no-store` or app-sensitive image is refused through
// `DecodeDiskPolicy`; the `CacheStore` enforces the same policy at submit as a second line.

#pragma once

#include "tessera/appfw/storage_cache.hpp"
#include "tessera/rendering/image/image_decode_cache.hpp"
#include "tessera/rendering/image/image_loader.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace tessera::runtime {
class IoTaskExecutor; // borrowed; the full interface stays out of this public header.
} // namespace tessera::runtime

namespace tessera::rendering::image {

// The `CacheStore` kind holding decoded rasters. A store used with this tier must register this
// kind (see `decoded_image_kind_config`) in its `CacheConfig::kinds`.
inline constexpr std::string_view kDecodedImageKind = "decoded-images";

// The entry layout version. Bump it whenever the decoded raster or the entry envelope changes; a
// changed value is automatically a miss, so an old entry is never interpreted as the new format.
inline constexpr std::uint32_t kDecodedImageDiskFormatVersion = 1;

// Default kind budget: 64 MiB total, at most 256 images, and a 32 MiB single entry (roughly a
// 4096 x 2048 RGBA raster); larger decodes stay memory-only.
[[nodiscard]] appfw::CacheKindConfig
decoded_image_kind_config(std::size_t max_bytes = 64U * 1024U * 1024U,
                          std::size_t max_entries = 256,
                          std::size_t max_entry_bytes = 32U * 1024U * 1024U);

// Deterministic cache entry name covering the content hash, decode target, decode limits and the
// format version. Valid under `is_valid_entry_name` and at most 128 bytes.
[[nodiscard]] std::string
decoded_image_entry_name(std::uint64_t content_hash, ImageLimits limits, DecodeTarget target,
                         std::uint32_t format_version = kDecodedImageDiskFormatVersion);

struct ImageDecodeDiskTierConfig {
    // Entry layout/fingerprint version in the key. A framework bump that changes the decode or the
    // envelope bumps this rather than migrating old entries (ADR-145: no migration).
    std::uint32_t format_version = kDecodedImageDiskFormatVersion;
    // Bound on remembered read misses, so a paint loop does not re-read a missing key every frame.
    // Oldest evicted first; a later write still populates the in-memory cache normally.
    std::size_t max_negative_entries = 256;
    // Requests one frame after a completed read populated the in-memory cache. UI thread; must not
    // throw (a host passes the loop's wake). Empty in tests.
    std::function<void()> wake;
};

class ImageDecodeDiskTier final : public DecodeDiskTier {
public:
    struct Stats {
        std::uint64_t loads = 0;           // async reads posted
        std::uint64_t hits = 0;            // valid entries inserted into the in-memory cache
        std::uint64_t misses = 0;          // reads that found no (or an unusable) entry
        std::uint64_t dropped = 0;         // corrupt/mismatched entries removed
        std::uint64_t writes = 0;          // entries persisted
        std::uint64_t write_failures = 0;  // puts the store refused or that failed
        std::uint64_t privacy_refused = 0; // puts refused by `DecodeDiskPolicy`
        std::uint64_t cancelled = 0;       // reads abandoned by `cancel()`
        std::uint64_t in_flight = 0;       // reads posted and not yet completed
    };

    // `store` and `executor` are borrowed and must outlive the tier. `executor` must be the
    // executor `store` runs on; the tier serializes an entry on it so no raster copy happens on the
    // UI thread. The store must have the `decoded-images` kind registered.
    ImageDecodeDiskTier(appfw::CacheStore& store, runtime::IoTaskExecutor& executor,
                        ImageDecodeDiskTierConfig config = {});
    ~ImageDecodeDiskTier() override;

    ImageDecodeDiskTier(const ImageDecodeDiskTier&) = delete;
    ImageDecodeDiskTier& operator=(const ImageDecodeDiskTier&) = delete;
    ImageDecodeDiskTier(ImageDecodeDiskTier&&) = delete;
    ImageDecodeDiskTier& operator=(ImageDecodeDiskTier&&) = delete;

    // Schedules an asynchronous serialize-and-store of `image`. False when the policy refuses the
    // write or the executor refused the submission; the cold path is unaffected either way. True
    // means the write runs exactly once, though the store may still refuse it later (counted as a
    // `write_failure`).
    [[nodiscard]] bool persist(std::shared_ptr<const DecodedImage> image, DecodeTarget target,
                               ImageLimits limits, DecodeDiskPolicy policy = {});

    // Cancels in-flight reads and refuses later submissions (host teardown). A completion that
    // arrives afterwards does nothing. Idempotent.
    void cancel() noexcept;

    [[nodiscard]] Stats stats() const;

    // `DecodeDiskTier`: called by the in-memory cache on a miss / after a retained decode.
    void on_decode_miss(std::span<const std::uint8_t> bytes, ImageLimits limits,
                        DecodeTarget target, ImageDecodeCache& cache,
                        DecodeDiskPolicy policy) override;
    void on_decode_stored(std::shared_ptr<const DecodedImage> image, ImageLimits limits,
                          DecodeTarget target, DecodeDiskPolicy policy) override;

    struct State;

private:
    std::shared_ptr<State> state_;
};

} // namespace tessera::rendering::image

// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/image/image_loader.hpp"

#include <cstdint>
#include <expected>
#include <list>
#include <memory>
#include <optional>
#include <span>

namespace tessera::rendering::image {

// FNV-1a content hash of encoded bytes: the identity half of every decode-cache key and of the
// texture key a decode produces. Public so an off-thread decoder (issue #1859) derives the exact
// key `acquire()` would, without duplicating the hash rule.
[[nodiscard]] std::uint64_t image_content_hash(std::span<const std::uint8_t> bytes) noexcept;

// One `lookup()` answer: a usable hit, a cached entry the caller's limits reject, or a miss.
// `hit()` is a usable decode; `error()` says why an existing entry cannot be served; neither is a
// miss. Lookups are stats-neutral, so an asynchronous decoder polling the cache does not perturb
// the `acquire()` hit/miss counters.
struct DecodeLookup {
    std::shared_ptr<const DecodedImage> image;
    std::optional<ImageError> error;

    [[nodiscard]] bool hit() const noexcept {
        return image != nullptr;
    }
    [[nodiscard]] bool miss() const noexcept {
        return image == nullptr && !error.has_value();
    }
};

struct ImageDecodeCacheConfig {
    // Bounded LRU over decoded RGBA8 buffers. A single image larger than `max_bytes` is decoded but
    // not retained (it still returns a value for that call), so it cannot flush the whole cache.
    std::uint32_t max_entries = 64;
    std::uint64_t max_bytes = 32ULL * 1024ULL * 1024ULL;
};

// Privacy policy for the optional disk tier (ADR-145): a `Cache-Control: no-store` response or an
// image the app marks sensitive is never persisted. It mirrors the app framework's
// `CacheWritePolicy` without making the image module depend on it; the concrete tier translates it.
struct DecodeDiskPolicy {
    bool no_store = false;
    bool app_sensitive = false;

    [[nodiscard]] bool refuses_write() const noexcept {
        return no_store || app_sensitive;
    }
};

class ImageDecodeCache;

// The second, disk tier behind the in-memory cache (ADR-145 decision 2). Declared here as a small
// seam so this library keeps no upward dependency; the concrete implementation
// (`ImageDecodeDiskTier`) lives in `tessera_image_disk_tier` over the app framework's `CacheStore`.
//
// Threading and lifetime: every method runs on the cache's thread (like the cache itself), must
// return without waiting, and reports a completed read with `ImageDecodeCache::store_loaded()`.
// The pointer is borrowed; the host destroys the tier before the cache it feeds (its destructor
// cancels in-flight reads), so a completion that arrives after both are gone does nothing.
class DecodeDiskTier {
public:
    DecodeDiskTier() = default;
    virtual ~DecodeDiskTier() = default;
    DecodeDiskTier(const DecodeDiskTier&) = delete;
    DecodeDiskTier& operator=(const DecodeDiskTier&) = delete;
    DecodeDiskTier(DecodeDiskTier&&) = delete;
    DecodeDiskTier& operator=(DecodeDiskTier&&) = delete;

    // A cache miss: schedule an asynchronous read of this key. `bytes` is not retained past the
    // call. Never blocks; a read that has not completed falls back to the cold decode.
    virtual void on_decode_miss(std::span<const std::uint8_t> bytes, ImageLimits limits,
                                DecodeTarget target, ImageDecodeCache& cache,
                                DecodeDiskPolicy policy) = 0;

    // A decode was retained: schedule an asynchronous write under `limits`/`target`. The shared
    // decode is passed so the tier can serialize it on the I/O lane rather than on this thread.
    // Never blocks.
    virtual void on_decode_stored(std::shared_ptr<const DecodedImage> image, ImageLimits limits,
                                  DecodeTarget target, DecodeDiskPolicy policy) = 0;
};

// Decodes embedded image bytes once per content hash and keeps the RGBA8 result in a bounded LRU.
//
// Contract:
// - `acquire()` decodes on a miss and returns a stable pointer to the cached decode; hits do no
//   decode, no allocation and no filesystem access.
// - The returned pointer is stable until that entry is evicted or `clear()` runs.
// - Eviction is deterministic (least-recently-used first).
// - Keys are the FNV-1a content hash of the encoded bytes plus the decode target (a size bucket
//   from `decode_target_for`, or original), so a changed asset is a new key, two display sizes in
//   one bucket share a decode, and an image whose layout grows past its bucket is decoded again.
//   A target no smaller than the source decodes at source size and shares the original entry.
// - Decoding is a pure function of bytes + limits; failures are values and are never cached.
// - Not thread-safe; one instance per rendering thread.
class ImageDecodeCache {
public:
    struct Stats {
        std::uint64_t hits = 0;      // acquire() served from the cache
        std::uint64_t misses = 0;    // acquire() with no entry (including failed decodes)
        std::uint64_t decodes = 0;   // successful stb_image decodes
        std::uint64_t evictions = 0; // entries dropped to stay inside the bounds
        std::uint32_t entries = 0;
        std::uint64_t bytes = 0; // sum of decoded RGBA bytes
    };

    explicit ImageDecodeCache(ImageDecodeCacheConfig config = {});
    ~ImageDecodeCache();

    ImageDecodeCache(const ImageDecodeCache&) = delete;
    ImageDecodeCache& operator=(const ImageDecodeCache&) = delete;
    ImageDecodeCache(ImageDecodeCache&&) = delete;
    ImageDecodeCache& operator=(ImageDecodeCache&&) = delete;

    // Returns a shared, immutable decode: callers may hold it across cache eviction. Oversized
    // images (one decode above `max_bytes`) are returned but not retained. On a miss the attached
    // disk tier (if any) is asked for an asynchronous load, but this call never waits for it: it
    // decodes cold, exactly as before.
    [[nodiscard]] std::expected<std::shared_ptr<const DecodedImage>, ImageError>
    acquire(std::span<const std::uint8_t> bytes, ImageLimits limits = {}, DecodeTarget target = {},
            DecodeDiskPolicy policy = {});

    // Declares `region` immutable, and alive, for as long as this cache is: an embedded asset
    // bundle's data blob. `content_hash()` then reads the bytes of a span inside it only once.
    // A new region forgets the hashes of the old one; an empty one turns the memo off.
    void set_immutable_region(std::span<const std::uint8_t> region) noexcept;

    // `image_content_hash(bytes)`, remembered for a span inside the immutable region. Every paint
    // looks its pictures up by content, so without this each frame re-reads every encoded byte it
    // draws. Bytes outside the region (a fetched picture, whose buffer may be reused for another
    // one) are hashed on every call.
    [[nodiscard]] std::uint64_t content_hash(std::span<const std::uint8_t> bytes) const;

    // Hit-only query for a decode an asynchronous decoder can consult each frame without decoding
    // inline. It applies the caller's limits exactly as `acquire()` would and moves a hit to the
    // front of the LRU, but it never decodes, never waits and never changes the cache's counters.
    [[nodiscard]] DecodeLookup lookup(std::span<const std::uint8_t> bytes, ImageLimits limits = {},
                                      DecodeTarget target = {});

    // The largest cached decode of these bytes at any target, or null: what a paint can show while
    // the size it wants is still decoding. Stats-neutral, never decodes, applies `limits`.
    [[nodiscard]] std::shared_ptr<const DecodedImage> largest(std::span<const std::uint8_t> bytes,
                                                              ImageLimits limits = {}) const;

    // Asks the attached disk tier to load this key asynchronously (a no-op without a tier, when
    // the policy refuses persistence, or when the tier already has the read in flight or knows the
    // entry is missing). A completed load arrives through `store_loaded()` and is a normal hit
    // afterwards. Never waits.
    void prefetch(std::span<const std::uint8_t> bytes, ImageLimits limits = {},
                  DecodeTarget target = {}, DecodeDiskPolicy policy = {});

    // Stores a decode produced off this cache's `acquire()` path (an asynchronous decoder) under
    // the key `acquire()` would use for `target`, and lets the disk tier persist it. The entry
    // joins the LRU and may evict others. An image without a content hash (0) or larger than the
    // byte budget is not retained; the caller still holds the returned decode.
    void store(std::shared_ptr<const DecodedImage> image, DecodeTarget target = {},
               ImageLimits limits = {}, DecodeDiskPolicy policy = {});

    // Inserts a decode read back from the disk tier without asking the tier to write it again. The
    // tier validates the entry (size, target, content hash, checksum) before calling this.
    void store_loaded(std::shared_ptr<const DecodedImage> image, DecodeTarget target = {},
                      ImageLimits limits = {});

    // Attaches (or detaches, with null) the optional disk tier. The pointer is borrowed; see
    // `DecodeDiskTier` for the lifetime rule. Off by default.
    void set_disk_tier(DecodeDiskTier* tier) noexcept;
    [[nodiscard]] bool has_disk_tier() const noexcept;

    void clear();

    [[nodiscard]] Stats stats() const;

private:
    struct Impl;
    // Shared insertion/eviction path; false when the image is too large to retain.
    bool insert(std::shared_ptr<const DecodedImage> image, DecodeTarget target);
    std::unique_ptr<Impl> impl_;
};

} // namespace tessera::rendering::image

// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/image/image_loader.hpp"
#include "tessera/rendering/rhi/device.hpp"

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
    // images (one decode above `max_bytes`) are returned but not retained.
    [[nodiscard]] std::expected<std::shared_ptr<const DecodedImage>, ImageError>
    acquire(std::span<const std::uint8_t> bytes, ImageLimits limits = {}, DecodeTarget target = {});

    // Hit-only query for a decode an asynchronous decoder can consult each frame without decoding
    // inline. It applies the caller's limits exactly as `acquire()` would and moves a hit to the
    // front of the LRU, but it never decodes and never changes the hit/miss/decode counters.
    [[nodiscard]] DecodeLookup lookup(std::span<const std::uint8_t> bytes, ImageLimits limits = {},
                                      DecodeTarget target = {});

    // Stores a decode produced off this cache's `acquire()` path (an asynchronous decoder) under
    // the key `acquire()` would use for `target`. The entry joins the LRU and may evict others.
    // An image without a content hash (0) or larger than the byte budget is not retained; the
    // caller still holds the returned decode.
    void store(std::shared_ptr<const DecodedImage> image, DecodeTarget target = {});

    void clear();

    [[nodiscard]] Stats stats() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace tessera::rendering::image

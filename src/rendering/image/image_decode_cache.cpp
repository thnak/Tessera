// SPDX-License-Identifier: MIT

#include "tessera/rendering/image/image_decode_cache.hpp"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <list>
#include <unordered_map>
#include <utility>

namespace tessera::rendering::image {
namespace {

std::uint64_t decoded_bytes(const DecodedImage& image) noexcept {
    return static_cast<std::uint64_t>(image.rgba.size());
}

} // namespace

// FNV-1a content hash, matching the identity rule used by the vector document/texture keys: the
// hash only selects a bucket, and colliding content is an accepted (documented) risk rather than a
// correctness break, because an embedded bundle cannot contain two assets with the same bytes.
std::uint64_t image_content_hash(std::span<const std::uint8_t> bytes) noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const std::uint8_t byte : bytes) {
        hash = (hash ^ byte) * 1099511628211ULL;
    }
    return hash;
}

struct ImageDecodeCache::Impl {
    struct Key {
        std::uint64_t hash = 0;
        std::uint32_t width = 0; // the decoded size, 0 x 0 for source size
        std::uint32_t height = 0;
        [[nodiscard]] bool operator==(const Key&) const noexcept = default;
    };
    struct KeyHash {
        [[nodiscard]] std::size_t operator()(const Key& key) const noexcept {
            std::uint64_t h = key.hash;
            h ^= (static_cast<std::uint64_t>(key.width) << 32 | key.height) * 0x9E3779B97F4A7C15ULL;
            return static_cast<std::size_t>(h ^ (h >> 29));
        }
    };

    struct Entry {
        Key key;
        std::shared_ptr<const DecodedImage> image;
        std::uint64_t bytes = 0;
    };

    explicit Impl(ImageDecodeCacheConfig cache_config)
        : config(std::move(cache_config)) {
        config.max_entries = std::max(2U, config.max_entries);
        config.max_bytes = std::max<std::uint64_t>(4ULL, config.max_bytes);
    }

    void evict_until_fits(std::uint64_t incoming_bytes) {
        while (entries.size() >= config.max_entries ||
               total_bytes + incoming_bytes > config.max_bytes) {
            if (entries.empty()) {
                break;
            }
            total_bytes -= entries.back().bytes;
            index.erase(entries.back().key);
            entries.pop_back();
            ++stats.evictions;
        }
    }

    [[nodiscard]] Stats snapshot() const {
        Stats result = stats;
        result.entries = static_cast<std::uint32_t>(entries.size());
        result.bytes = total_bytes;
        return result;
    }

    ImageDecodeCacheConfig config;
    std::list<Entry> entries;
    std::unordered_map<Key, std::list<Entry>::iterator, KeyHash> index;
    std::uint64_t total_bytes = 0;
    Stats stats;
    // Borrowed optional second tier (ADR-145). Only mutated on this cache's thread.
    DecodeDiskTier* disk_tier = nullptr;

    // Hashes of spans inside `immutable`, keyed by their start; see `content_hash()`.
    struct Remembered {
        std::size_t size = 0;
        std::uint64_t hash = 0;
    };
    std::span<const std::uint8_t> immutable;
    mutable std::unordered_map<const std::uint8_t*, Remembered> hashes;

    [[nodiscard]] bool inside_immutable(std::span<const std::uint8_t> bytes) const noexcept {
        // std::less: a total order over unrelated pointers, which `<` does not give.
        const std::less<const std::uint8_t*> before;
        return !bytes.empty() && !before(bytes.data(), immutable.data()) &&
               !before(immutable.data() + immutable.size(), bytes.data() + bytes.size());
    }
};

ImageDecodeCache::ImageDecodeCache(ImageDecodeCacheConfig config)
    : impl_(std::make_unique<Impl>(config)) {}

ImageDecodeCache::~ImageDecodeCache() = default;

void ImageDecodeCache::set_immutable_region(std::span<const std::uint8_t> region) noexcept {
    impl_->immutable = region;
    impl_->hashes.clear();
}

std::uint64_t ImageDecodeCache::content_hash(std::span<const std::uint8_t> bytes) const {
    if (!impl_->inside_immutable(bytes)) {
        return image_content_hash(bytes);
    }
    // A bundle has a few hundred assets; the bound only stops a caller slicing one at every offset.
    constexpr std::size_t kMaxRemembered = 4096;
    const auto found = impl_->hashes.find(bytes.data());
    if (found != impl_->hashes.end() && found->second.size == bytes.size()) {
        return found->second.hash;
    }
    const std::uint64_t hash = image_content_hash(bytes);
    if (found != impl_->hashes.end()) {
        found->second = {bytes.size(), hash};
    } else if (impl_->hashes.size() < kMaxRemembered) {
        impl_->hashes.emplace(bytes.data(), Impl::Remembered{bytes.size(), hash});
    }
    return hash;
}

std::expected<std::shared_ptr<const DecodedImage>, ImageError>
ImageDecodeCache::acquire(std::span<const std::uint8_t> bytes, ImageLimits limits,
                          DecodeTarget target, DecodeDiskPolicy policy) {
    DecodeLookup found = lookup(bytes, limits, target);
    if (found.hit()) {
        ++impl_->stats.hits;
        return std::move(found.image);
    }
    if (found.error.has_value()) {
        return std::unexpected(*found.error);
    }

    ++impl_->stats.misses;
    // Ask the disk tier for this key, but never wait: the cold decode below is the fallback (and
    // what the first frame of a launch always sees).
    prefetch(bytes, limits, target, policy);
    auto decoded = decode_image(bytes, limits, target);
    if (!decoded.has_value()) {
        return std::unexpected(decoded.error());
    }
    ++impl_->stats.decodes;
    decoded->content_hash = content_hash(bytes);
    auto shared = std::make_shared<const DecodedImage>(std::move(*decoded));
    store(shared, target, limits, policy);
    return shared;
}

void ImageDecodeCache::prefetch(std::span<const std::uint8_t> bytes, ImageLimits limits,
                                DecodeTarget target, DecodeDiskPolicy policy) {
    if (impl_->disk_tier == nullptr || policy.refuses_write()) {
        return;
    }
    impl_->disk_tier->on_decode_miss(bytes, limits, target, *this, policy);
}

DecodeLookup ImageDecodeCache::lookup(std::span<const std::uint8_t> bytes, ImageLimits limits,
                                      DecodeTarget target) {
    const std::uint64_t hash = content_hash(bytes);
    // The key is the target as asked; a target that turns out not to shrink the image decodes at
    // source size and is stored under the original key (see `store`).
    const Impl::Key key{hash, target.original() ? 0U : target.width,
                        target.original() ? 0U : target.height};
    auto found = impl_->index.find(key);
    if (found == impl_->index.end() && key.width != 0) {
        // A source-size decode already cached serves any target that would not shrink it.
        const auto original = impl_->index.find(Impl::Key{hash, 0, 0});
        if (original != impl_->index.end()) {
            const DecodedImage& full = *original->second->image;
            if (fit_decode_size(full.source_width, full.source_height, target).width ==
                    full.width &&
                fit_decode_size(full.source_width, full.source_height, target).height ==
                    full.height) {
                found = original;
            }
        }
    }
    if (found == impl_->index.end()) {
        return {};
    }
    // The entry may have been decoded under looser limits; the caller's limits still apply, so a
    // hit is judged exactly as a fresh decode of the same bytes would be.
    const DecodedImage& cached = *found->second->image;
    if (bytes.empty() || limits.max_input_bytes == 0U || limits.max_width == 0U ||
        limits.max_height == 0U || limits.max_pixels == 0U) {
        return {nullptr, ImageError::invalid_argument};
    }
    if (bytes.size() > limits.max_input_bytes) {
        return {nullptr, ImageError::input_too_large};
    }
    if (cached.source_width > limits.max_width || cached.source_height > limits.max_height ||
        static_cast<std::uint64_t>(cached.source_width) * cached.source_height >
            limits.max_pixels) {
        return {nullptr, ImageError::limit_exceeded};
    }
    // A hit moves the entry to the front (deterministic LRU order).
    impl_->entries.splice(impl_->entries.begin(), impl_->entries, found->second);
    return {found->second->image, std::nullopt};
}

std::shared_ptr<const DecodedImage> ImageDecodeCache::largest(std::span<const std::uint8_t> bytes,
                                                              ImageLimits limits) const {
    if (bytes.empty() || bytes.size() > limits.max_input_bytes) {
        return nullptr;
    }
    const std::uint64_t hash = content_hash(bytes);
    std::shared_ptr<const DecodedImage> best;
    for (const Impl::Entry& entry : impl_->entries) {
        const DecodedImage& image = *entry.image;
        if (entry.key.hash != hash || image.source_width > limits.max_width ||
            image.source_height > limits.max_height ||
            static_cast<std::uint64_t>(image.source_width) * image.source_height >
                limits.max_pixels) {
            continue;
        }
        if (best == nullptr || image.width > best->width) {
            best = entry.image;
        }
    }
    return best;
}

void ImageDecodeCache::store(std::shared_ptr<const DecodedImage> image, DecodeTarget target,
                             ImageLimits limits, DecodeDiskPolicy policy) {
    if (image == nullptr || image->content_hash == 0) {
        return;
    }
    std::shared_ptr<const DecodedImage> stored = image;
    if (!insert(std::move(image), target)) {
        // Not cacheable (a single huge image cannot flush the whole cache on every request); a
        // decode that is not retained is not persisted either, so the tier never grows an entry the
        // in-memory policy rejected.
        return;
    }
    if (impl_->disk_tier != nullptr && !policy.refuses_write()) {
        impl_->disk_tier->on_decode_stored(std::move(stored), limits, target, policy);
    }
}

void ImageDecodeCache::store_loaded(std::shared_ptr<const DecodedImage> image, DecodeTarget target,
                                    ImageLimits limits) {
    (void)limits; // The tier validates the entry against the caller's limits before calling this.
    if (image == nullptr || image->content_hash == 0) {
        return;
    }
    (void)insert(std::move(image), target);
}

bool ImageDecodeCache::insert(std::shared_ptr<const DecodedImage> image, DecodeTarget target) {
    const std::uint64_t bytes_used = decoded_bytes(*image);
    if (bytes_used > impl_->config.max_bytes) {
        return false;
    }
    Impl::Key key{image->content_hash, target.original() ? 0U : target.width,
                  target.original() ? 0U : target.height};
    impl_->evict_until_fits(bytes_used);
    // A decode that did not shrink is the source-size entry whatever target asked for it.
    if (image->width == image->source_width && image->height == image->source_height) {
        key = Impl::Key{image->content_hash, 0, 0};
    }
    if (const auto stale = impl_->index.find(key); stale != impl_->index.end()) {
        impl_->total_bytes -= stale->second->bytes;
        impl_->entries.erase(stale->second);
        impl_->index.erase(stale);
    }
    impl_->entries.push_front(Impl::Entry{key, std::move(image), bytes_used});
    impl_->index[key] = impl_->entries.begin();
    impl_->total_bytes += bytes_used;
    return true;
}

void ImageDecodeCache::set_disk_tier(DecodeDiskTier* tier) noexcept {
    impl_->disk_tier = tier;
}

bool ImageDecodeCache::has_disk_tier() const noexcept {
    return impl_->disk_tier != nullptr;
}

void ImageDecodeCache::clear() {
    impl_->entries.clear();
    impl_->index.clear();
    impl_->total_bytes = 0;
}

ImageDecodeCache::Stats ImageDecodeCache::stats() const {
    return impl_->snapshot();
}

} // namespace tessera::rendering::image

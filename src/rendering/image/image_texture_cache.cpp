// SPDX-License-Identifier: MIT

#include "tessera/rendering/image/image_texture_cache.hpp"

#include <algorithm>
#include <cstddef>
#include <exception>
#include <list>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tessera::rendering::image {
namespace {

constexpr std::uint32_t kBytesPerPixel = 4;

struct ImageTextureKeyHash {
    [[nodiscard]] std::size_t operator()(const ImageTextureKey& key) const noexcept;
};

[[nodiscard]] std::size_t hash_key(const ImageTextureKey& key) noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    const auto mix = [&hash](std::uint64_t value) { hash = (hash ^ value) * 1099511628211ULL; };
    mix(key.content_hash);
    mix(key.width);
    mix(key.height);
    mix(static_cast<std::uint64_t>(key.format));
    mix(static_cast<std::uint64_t>(key.filter));
    mix(key.levels);
    return static_cast<std::size_t>(hash);
}

std::size_t ImageTextureKeyHash::operator()(const ImageTextureKey& key) const noexcept {
    return hash_key(key);
}

// Deterministic nearest resampling to the requested raster extent: the destination pixel center
// maps to a source pixel, exactly like CpuCanvas::blit_texture, so the CPU golden and the uploaded
// texture agree. No filtering, no floating point: the mapping is integer math.
[[nodiscard]] std::vector<std::uint8_t>
resample_nearest(const DecodedImage& image, std::uint32_t width, std::uint32_t height) {
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * height * kBytesPerPixel, 0);
    for (std::uint32_t y = 0; y < height; ++y) {
        const std::uint64_t numerator_y = (2ULL * y + 1ULL) * image.height;
        const std::uint32_t source_y = std::min<std::uint32_t>(
            static_cast<std::uint32_t>(numerator_y / (2ULL * height)), image.height - 1U);
        for (std::uint32_t x = 0; x < width; ++x) {
            const std::uint64_t numerator_x = (2ULL * x + 1ULL) * image.width;
            const std::uint32_t source_x = std::min<std::uint32_t>(
                static_cast<std::uint32_t>(numerator_x / (2ULL * width)), image.width - 1U);
            const std::size_t source =
                (static_cast<std::size_t>(source_y) * image.width + source_x) * kBytesPerPixel;
            const std::size_t destination =
                (static_cast<std::size_t>(y) * width + x) * kBytesPerPixel;
            for (std::uint32_t channel = 0; channel < kBytesPerPixel; ++channel) {
                pixels[destination + channel] = image.rgba[source + channel];
            }
        }
    }
    return pixels;
}

} // namespace

struct ImageTextureCache::Impl {
    struct Entry {
        ImageTextureKey key;
        std::unique_ptr<rhi::Texture> texture;
        rhi::Extent2D extent;
        std::uint64_t bytes = 0;
    };

    Impl(rhi::Device& target_device, ImageTextureCacheConfig cache_config)
        : device(target_device),
          config(std::move(cache_config)) {
        config.max_entries = std::max(1U, config.max_entries);
        config.max_bytes = std::max<std::uint64_t>(kBytesPerPixel, config.max_bytes);
    }

    // D7 health poll: a Lost -> Ready transition is a new texture generation, so every texture
    // created before the loss is invalid and the cache is empty when rendering resumes.
    [[nodiscard]] bool observe_device() {
        const rhi::DeviceStatus status = device.status();
        if (status == rhi::DeviceStatus::Lost) {
            if (!device_lost) {
                device_lost = true;
                clear_entries();
                ++stats.invalidations;
            }
        } else if (device_lost) {
            device_lost = false;
            ++generation;
            clear_entries();
            ++stats.invalidations;
        }
        return device_lost;
    }

    void clear_entries() {
        entries.clear(); // unique_ptr destruction is the only release path: RHI owns the memory
        index.clear();
        total_bytes = 0;
        retired.clear(); // loss/invalidate: nothing recorded against these textures can still run
        retired_bytes = 0;
    }

    // An evicted texture may still be referenced by a draw already recorded this frame, so it is
    // parked here until end_frame() instead of being destroyed. The parking lot is bounded by the
    // cache's own limits; past that the oldest parked texture is destroyed anyway (the pre-existing
    // behavior), counted in forced_releases.
    void retire(Entry& victim) {
        retired_bytes += victim.bytes;
        retired.push_back(Retired{std::move(victim.texture), victim.bytes, frame});
        while (!retired.empty() &&
               (retired.size() > config.max_entries || retired_bytes > config.max_bytes)) {
            retired_bytes -= retired.front().bytes;
            retired.erase(retired.begin());
            ++stats.forced_releases;
        }
    }

    void evict_until_fits(std::uint64_t incoming_bytes) {
        while (!entries.empty() && (entries.size() >= config.max_entries ||
                                    total_bytes + incoming_bytes > config.max_bytes)) {
            Entry& victim = entries.back();
            total_bytes -= victim.bytes;
            index.erase(victim.key);
            retire(victim);
            entries.pop_back();
            ++stats.evictions;
        }
    }

    // Drops every entry, for the memory-pressure path (issue #705). The cache cannot tell which
    // entries the current frame references - it has no per-frame reference set - so "idle" here
    // means "everything", and the caller is responsible for calling this only at a point where the
    // frame's recorded commands are not relying on these textures.
    //
    // That is why this is NOT what `acquire` calls on its retry: `acquire` runs while the frame is
    // being recorded, so it uses `evict_until_fits` (which respects the parking lot) instead. This
    // entry point exists for the pressure path, which runs between frames.
    std::uint64_t evict_all_idle() {
        const std::uint64_t released = total_bytes;
        while (!entries.empty()) {
            Entry& victim = entries.back();
            total_bytes -= victim.bytes;
            index.erase(victim.key);
            retire(victim);
            entries.pop_back();
            ++stats.evictions;
        }
        return released;
    }

    [[nodiscard]] Stats snapshot() const {
        Stats result = stats;
        result.retired = static_cast<std::uint32_t>(retired.size());
        result.entries = static_cast<std::uint32_t>(entries.size());
        result.bytes = total_bytes;
        return result;
    }

    rhi::Device& device;
    ImageTextureCacheConfig config;
    struct Retired {
        std::unique_ptr<rhi::Texture> texture;
        std::uint64_t bytes = 0;
        std::uint64_t frame = 0; // advance_frame() count when it was parked
    };
    std::uint64_t frame = 0;
    std::vector<Retired> retired;
    std::uint64_t retired_bytes = 0;
    std::list<Entry> entries;
    std::unordered_map<ImageTextureKey, std::list<Entry>::iterator, ImageTextureKeyHash> index;
    std::uint64_t total_bytes = 0;
    std::uint64_t generation = 0;
    bool device_lost = false;
    Stats stats;
};

ImageTextureCache::ImageTextureCache(rhi::Device& device, ImageTextureCacheConfig config)
    : impl_(std::make_unique<Impl>(device, config)) {}

ImageTextureCache::~ImageTextureCache() = default;

bool ImageTextureCache::supports_mipmaps() const {
    return impl_->device.supports_texture_mipmaps(impl_->config.format);
}

std::expected<CachedImageTexture, ImageTextureError>
ImageTextureCache::acquire(const DecodedImage& image, const ImageTextureKey& key) {
    if (impl_->observe_device()) {
        return std::unexpected(ImageTextureError::device_lost);
    }
    if (key.width == 0U || key.height == 0U || key.content_hash == 0U || image.width == 0U ||
        image.height == 0U ||
        image.rgba.size() != static_cast<std::size_t>(image.width) * image.height * 4U ||
        key.levels == 0U ||
        key.levels > rhi::full_mip_levels(rhi::Extent2D{key.width, key.height})) {
        return std::unexpected(ImageTextureError::invalid_request);
    }
    const std::uint64_t row_bytes = static_cast<std::uint64_t>(key.width) * kBytesPerPixel;
    // The chain's lower levels add up to about a third of the base level; count them exactly so the
    // byte limit holds for a mipmapped entry too.
    std::uint64_t entry_bytes = 0;
    for (std::uint32_t level = 0; level < key.levels; ++level) {
        entry_bytes += static_cast<std::uint64_t>(std::max(1U, key.width >> level)) *
                       std::max(1U, key.height >> level) * kBytesPerPixel;
    }
    if (entry_bytes > impl_->config.max_bytes) {
        return std::unexpected(ImageTextureError::entry_too_large);
    }

    if (const auto found = impl_->index.find(key); found != impl_->index.end()) {
        impl_->entries.splice(impl_->entries.begin(), impl_->entries, found->second);
        ++impl_->stats.hits;
        return CachedImageTexture{found->second->texture.get(), found->second->extent};
    }

    ++impl_->stats.misses;
    // A raster extent equal to the decoded extent needs no resample: the nearest rule maps pixel x
    // to floor((2x + 1) * w / (2w)) = x, so the decoded bytes already are the raster. Skipping the
    // per-pixel pass (about 50 ms for a 4K image) and its copy is exact, not an approximation.
    std::vector<std::uint8_t> resampled;
    const std::uint8_t* pixels = image.rgba.data();
    if (image.width != key.width || image.height != key.height) {
        resampled = resample_nearest(image, key.width, key.height);
        pixels = resampled.data();
        ++impl_->stats.resamples;
    }
    rhi::TextureDesc desc;
    desc.extent = rhi::Extent2D{key.width, key.height};
    desc.format = key.format;
    desc.pixels = pixels;
    desc.row_pitch = static_cast<std::size_t>(row_bytes);
    // Sampler state is fixed at creation, so the key's filter is the texture's filter: a second
    // variant of the same image at a different filter is a separate entry.
    desc.filter = key.filter;
    desc.address = impl_->config.address;
    // A decoded image is a texture, not a glyph atlas or a path cache: it is charged to `Texture`
    // so the image cache's own `max_bytes` and the device's category total can be compared (RHI
    // 1.14, issue #703).
    desc.category = rhi::MemoryCategory::Texture;
    desc.levels = key.levels;

    // Evict BEFORE creating, not after (issue #705). The old order allocated the new texture while
    // the cache still held its full budget, so on a device near OOM the eviction that would have
    // made room had not happened yet and the creation failed for no reason. Evicting first means
    // the allocation sees the memory it is about to be given.
    impl_->evict_until_fits(entry_bytes);

    std::unique_ptr<rhi::Texture> texture;
    try {
        texture = impl_->device.create_texture(desc);
    } catch (const std::exception&) {
        // Section 7: evict, then retry once. The first eviction above only made room inside this
        // cache's own budget; a real OOM means the *device* is full, so drop everything the current
        // frame does not reference and try exactly once more. A second failure is reported, not
        // retried again: an unbounded retry loop on a full device is a hang, not a recovery.
        impl_->evict_all_idle();
        try {
            texture = impl_->device.create_texture(desc);
        } catch (const std::exception&) {
            // Issue #1790: a terminal failure after the retry is recorded on the RHI device as the
            // layer-0 seam value; the host drains and forwards it to its pressure detector.
            impl_->device.report_allocation_failure();
            return std::unexpected(ImageTextureError::upload_failed);
        }
        if (!texture) {
            impl_->device.report_allocation_failure();
            return std::unexpected(ImageTextureError::upload_failed);
        }
        ++impl_->stats.oom_retries;
    }
    if (!texture) {
        impl_->device.report_allocation_failure();
        return std::unexpected(ImageTextureError::upload_failed);
    }
    ++impl_->stats.uploads;

    impl_->entries.push_front(Impl::Entry{key, std::move(texture), desc.extent, entry_bytes});
    impl_->index[key] = impl_->entries.begin();
    impl_->total_bytes += entry_bytes;
    return CachedImageTexture{impl_->entries.front().texture.get(), impl_->entries.front().extent};
}

void ImageTextureCache::end_frame() {
    impl_->retired.clear();
    impl_->retired_bytes = 0;
}

void ImageTextureCache::advance_frame() {
    std::erase_if(impl_->retired, [&](const Impl::Retired& parked) {
        if (parked.frame == impl_->frame) {
            return false;
        }
        impl_->retired_bytes -= parked.bytes;
        return true;
    });
    ++impl_->frame;
}

void ImageTextureCache::invalidate_all() {
    impl_->clear_entries();
    ++impl_->stats.invalidations;
}

std::uint64_t ImageTextureCache::evict_idle() {
    return impl_->evict_all_idle();
}

void ImageTextureCache::notify_device_lost() {
    impl_->clear_entries();
    impl_->device_lost = true;
    ++impl_->stats.invalidations;
}

std::uint64_t ImageTextureCache::generation() const {
    return impl_->generation;
}

std::uint32_t ImageTextureCache::entry_count() const {
    return static_cast<std::uint32_t>(impl_->entries.size());
}

std::uint64_t ImageTextureCache::byte_count() const {
    return impl_->total_bytes;
}

ImageTextureCache::Stats ImageTextureCache::stats() const {
    return impl_->snapshot();
}

} // namespace tessera::rendering::image

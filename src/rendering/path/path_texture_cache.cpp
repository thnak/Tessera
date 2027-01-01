// SPDX-License-Identifier: MIT

#include "path_texture_key_hash.hpp"
#include "phase_texture_pool.hpp"
#include "tessera/rendering/path/gpu_path_document.hpp"
#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/path/path_renderer.hpp"
#include "tessera/rendering/path/path_scale.hpp"
#include "tessera/rendering/path/path_texture_cache.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <limits>
#include <list>
#include <optional>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tessera::rendering::path {
namespace {

constexpr std::uint32_t kBytesPerPixel = 4;
// Hard guard against degenerate requests. A 16384-pixel edge keeps width/height products and
// `uint32_t` row pitches well inside range; anything larger is a caller bug, not a cache policy.
constexpr std::uint32_t kMaxRasterExtent = 16384;

[[nodiscard]] PathTextureError map_raster_error(RasterError error) noexcept {
    switch (error) {
    case RasterError::invalid_target:
    case RasterError::invalid_path:
    case RasterError::invalid_paint:
        return PathTextureError::invalid_request;
    case RasterError::unsupported_backend:
    case RasterError::backend_failure:
        break;
    }
    return PathTextureError::rasterize_failed;
}

[[nodiscard]] std::uint32_t ceil_scale(std::uint32_t size, std::uint32_t scale_milli) noexcept {
    const std::uint64_t scaled =
        static_cast<std::uint64_t>(size) * static_cast<std::uint64_t>(scale_milli);
    return static_cast<std::uint32_t>((scaled + 999ULL) / 1000ULL);
}

} // namespace

struct PathTextureCache::Impl {
    struct Entry {
        PathTextureKey key;
        std::unique_ptr<rhi::Texture> texture;
        rhi::Extent2D extent;
        std::uint64_t bytes = 0;
    };

    Impl(rhi::Device& target_device, PathRasterizer& path_rasterizer,
         PathTextureCacheConfig cache_config)
        : device(target_device),
          rasterizer(path_rasterizer),
          config(cache_config),
          // Half of each LRU bound on top: room for the animations of a window, still bounded.
          phases(std::max(1U, cache_config.max_entries / 2U), cache_config.max_bytes / 2U) {
        config.max_entries = std::max(1U, config.max_entries);
        config.max_bytes = std::max<std::uint64_t>(kBytesPerPixel, config.max_bytes);
    }

    // D7 health poll. A Lost -> Ready transition is a new texture generation: every texture created
    // before the loss is invalid, so the cache must be empty when rendering resumes.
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
        bytes = 0;
        phases.clear();
        retired.clear(); // loss/invalidate: nothing recorded against these textures can still run
        // Queued GPU rasters point at textures that were just destroyed.
        gpu_pending.clear();
        if (gpu != nullptr) {
            gpu->discard_pending();
        }
    }

    // An evicted texture may still be referenced by a draw already recorded this frame or by a
    // frame the GPU is running, so it is parked until a frame boundary says those finished. No size
    // bound: destroying one early leaves the draw list or the GPU with a destroyed texture.
    void retire(Entry& victim) {
        // A texture still waiting for its GPU raster is submitted now, while it is alive, and kept
        // one more frame: the copy into it is in flight after this and may not outlive it.
        const bool awaiting_gpu =
            std::find(gpu_pending.begin(), gpu_pending.end(), victim.key) != gpu_pending.end();
        if (awaiting_gpu) {
            (void)submit_pending();
        }
        retired.push_back(Retired{std::move(victim.texture), frame, awaiting_gpu});
    }

    void evict_until_fits(std::uint64_t incoming_bytes) {
        while (!entries.empty() && (entries.size() >= config.max_entries ||
                                    bytes + incoming_bytes > config.max_bytes)) {
            Entry& victim = entries.back();
            bytes -= victim.bytes;
            index.erase(victim.key);
            retire(victim);
            entries.pop_back();
            ++stats.evictions;
        }
    }

    [[nodiscard]] rhi::TextureDesc base_texture_desc(rhi::Extent2D extent) const {
        rhi::TextureDesc desc;
        desc.extent = extent;
        desc.format = config.format;
        desc.filter = config.filter;
        desc.address = config.address;
        // The path cache is a bounded pool with its own budget row (RHI 1.14, issue #703).
        desc.category = rhi::MemoryCategory::PathCache;
        return desc;
    }

    [[nodiscard]] CachedPathTexture insert_entry(const PathTextureKey& key,
                                                 std::unique_ptr<rhi::Texture> texture,
                                                 rhi::Extent2D extent, std::uint64_t entry_bytes) {
        evict_until_fits(entry_bytes);
        const auto inserted =
            entries.emplace(entries.begin(), Entry{key, std::move(texture), extent, entry_bytes});
        index.emplace(key, inserted);
        bytes += entry_bytes;
        return CachedPathTexture{inserted->texture.get(), inserted->extent};
    }

    // Submits the queued GPU rasters. On failure the entries that were waiting are dropped, so the
    // next acquire() of the same key rasterizes on the CPU instead of serving blank pixels.
    [[nodiscard]] bool submit_pending() {
        if (gpu == nullptr || gpu_pending.empty()) {
            return true;
        }
        std::vector<PathTextureKey> waiting = std::move(gpu_pending);
        gpu_pending.clear();
        if (gpu->flush().has_value()) {
            return true;
        }
        for (const PathTextureKey& key : waiting) {
            const auto found = index.find(key);
            if (found == index.end()) {
                phases.invalidate(key);
                continue;
            }
            const auto entry = found->second;
            bytes -= entry->bytes;
            index.erase(found);
            retire(*entry);
            entries.erase(entry);
        }
        return false;
    }

    // Makes the raster just produced the texture served for `key`. `created` is null when the
    // pixels went into the texture `slot` already had.
    [[nodiscard]] CachedPathTexture store(const PathTextureKey& key,
                                          std::unique_ptr<rhi::Texture> created,
                                          rhi::Extent2D extent, std::uint64_t entry_bytes,
                                          PhaseTexturePool::Slot* slot) {
        if (created != nullptr) {
            ++stats.uploads;
        } else {
            ++stats.phase_reuses;
        }
        if (slot == nullptr) {
            return insert_entry(key, std::move(created), extent, entry_bytes);
        }
        if (created != nullptr) {
            slot->texture = std::move(created);
        }
        slot->valid = true;
        return CachedPathTexture{slot->texture.get(), extent};
    }

    // The GPU route for one miss: nothing when the policy keeps it on the CPU or the rasterizer
    // refuses (counted as a fallback), so the caller rasterizes on the CPU. The texture is created
    // without pixels, because the copy that fills it replaces every texel.
    //
    // `shapes` are in document units and `scale` is the raster scale: the GPU route encodes the
    // document once (shared by every size of the same geometry) and applies the scale on the
    // device, so a resize re-encodes and re-uploads no geometry. Only a scale outside the document
    // buckets falls back to pre-scaled shapes.
    [[nodiscard]] std::optional<CachedPathTexture>
    try_gpu(const PathTextureKey& key, std::span<const PathShape> shapes, float scale,
            rhi::Extent2D extent, std::uint64_t entry_bytes, std::span<const float> dash_phase,
            PhaseTexturePool::Slot* slot) {
        if (gpu == nullptr || !gpu_encodes_paints(shapes)) {
            return std::nullopt; // no GPU route, or gradient paints stay on the CPU (#1159)
        }
        const RasterRouteDecision decision =
            choose_raster_route({extent.width, extent.height, 0, gpu->available()}, route);
        if (decision.route != RasterRoute::gpu) {
            return std::nullopt;
        }
        std::unique_ptr<rhi::Texture> created;
        rhi::Texture* target = slot != nullptr ? slot->texture.get() : nullptr;
        if (target == nullptr) {
            try {
                created = device.create_texture(base_texture_desc(extent));
            } catch (const std::exception&) {
                return std::nullopt;
            }
            target = created.get();
        }
        if (target == nullptr) {
            return std::nullopt;
        }
        const std::uint64_t max_nodes = route.mode == RasterRouteMode::gpu_when_possible
                                            ? 0
                                            : row_node_bound(extent.width, extent.height, route);
        const auto document = documents.acquire(key, shapes, scale);
        std::vector<PathShape> scaled_storage;
        std::span<const PathShape> scaled = shapes;
        if (!document) {
            scaled_storage = scale_path_shapes(shapes, scale);
            if (!scaled_storage.empty()) {
                scaled = scaled_storage;
            }
        }
        const auto enqueue = [&] {
            return document ? gpu->enqueue(document, scale, *target, extent, max_nodes, dash_phase)
                            : gpu->enqueue(scaled, *target, extent, max_nodes);
        };
        auto queued = enqueue();
        if (!queued.has_value() && queued.error() == GpuRasterError::batch_full) {
            // The batch is full: submit it and queue this one in the next.
            if (submit_pending()) {
                queued = enqueue();
            }
        }
        if (!queued.has_value()) {
            ++stats.gpu_fallbacks;
            return std::nullopt;
        }
        ++stats.gpu_rasterizations;
        gpu_pending.push_back(key);
        return store(key, std::move(created), extent, entry_bytes, slot);
    }

    [[nodiscard]] std::expected<CachedPathTexture, PathTextureError>
    rasterize_and_upload(const PathTextureKey& key, std::span<const PathShape> shapes,
                         rhi::Extent2D extent, std::span<const float> dash_phase,
                         PhaseTexturePool::Slot* slot) {
        const std::uint64_t row_bytes = static_cast<std::uint64_t>(extent.width) * kBytesPerPixel;
        const std::uint64_t entry_bytes = row_bytes * extent.height;

        // Geometry and stroke scale together, so drawing the larger texture down into the logical
        // box restores the authored stroke width. A whole document is scaled as a unit; the rule is
        // shared with CPU-side sinks through path_scale.hpp.
        const float scale = static_cast<float>(key.scale_milli) / 1000.0f;
        if (auto gpu_texture = try_gpu(key, shapes, scale, extent, entry_bytes, dash_phase, slot)) {
            return *gpu_texture;
        }
        const std::vector<PathShape> scaled_storage = scale_path_shapes(shapes, scale);
        const std::span<const PathShape> to_rasterize =
            scaled_storage.empty() ? shapes : std::span<const PathShape>(scaled_storage);

        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(entry_bytes), 0);
        RasterTarget target{std::span<std::uint8_t>(pixels.data(), pixels.size()), extent.width,
                            extent.height, static_cast<std::uint32_t>(row_bytes)};

        ++stats.rasterizations;
        const auto raster = rasterizer.rasterize(to_rasterize, target);
        if (!raster.has_value()) {
            return std::unexpected(map_raster_error(raster.error()));
        }

        rhi::TextureDesc desc = base_texture_desc(extent);
        desc.pixels = pixels.data();
        desc.row_pitch = static_cast<std::size_t>(row_bytes);

        std::unique_ptr<rhi::Texture> created;
        try {
            if (slot != nullptr && slot->texture != nullptr) {
                slot->texture->write(pixels.data(), pixels.size());
                return store(key, nullptr, extent, entry_bytes, slot);
            }
            created = device.create_texture(desc);
        } catch (const std::exception&) {
            return std::unexpected(PathTextureError::upload_failed);
        }
        if (!created) {
            return std::unexpected(PathTextureError::upload_failed);
        }
        return store(key, std::move(created), extent, entry_bytes, slot);
    }

    rhi::Device& device;
    PathRasterizer& rasterizer;
    PathTextureCacheConfig config;
    PhaseTexturePool phases; // the moving dash phases, outside the LRU

    // Front = most recently used; eviction always takes the back, so the order is total and
    // deterministic for a fixed request sequence.
    struct Retired {
        std::unique_ptr<rhi::Texture> texture;
        std::uint64_t frame = 0; // boundaries passed when it was parked
        // A GPU raster copy into it was just submitted: end_frame() keeps it one more time.
        bool gpu_inflight = false;
    };
    std::uint64_t frame = 0; // frame boundaries passed (advance_frame)
    PathRenderer* gpu = nullptr;
    RasterRouteConfig route;
    GpuPathDocumentCache documents;          // encoded geometry shared by every size of a path
    std::vector<PathTextureKey> gpu_pending; // keys whose rasters are queued, not yet submitted
    std::vector<Retired> retired;
    std::list<Entry> entries;
    std::unordered_map<PathTextureKey, std::list<Entry>::iterator, PathTextureKeyHash> index;
    std::uint64_t bytes = 0;
    std::uint64_t generation = 0;
    bool device_lost = false;
    Stats stats;
};

PathTextureCache::PathTextureCache(rhi::Device& device, PathRasterizer& rasterizer,
                                   PathTextureCacheConfig config)
    : impl_(std::make_unique<Impl>(device, rasterizer, config)) {}

PathTextureCache::~PathTextureCache() = default;

std::expected<CachedPathTexture, PathTextureError>
PathTextureCache::acquire(const PathTextureKey& key, const PathShape& shape,
                          std::span<const float> dash_phase) {
    return acquire(key, std::span<const PathShape>(&shape, 1), dash_phase);
}

std::expected<CachedPathTexture, PathTextureError>
PathTextureCache::acquire(const PathTextureKey& key, std::span<const PathShape> shapes,
                          std::span<const float> dash_phase) {
    if (impl_->observe_device()) {
        return std::unexpected(PathTextureError::device_lost);
    }

    // A hit is a map lookup plus a list splice: no rasterizer call, no device call, no allocation.
    const auto found = impl_->index.find(key);
    if (found != impl_->index.end()) {
        impl_->entries.splice(impl_->entries.begin(), impl_->entries, found->second);
        ++impl_->stats.hits;
        return CachedPathTexture{found->second->texture.get(), found->second->extent};
    }
    const bool phased = !dash_phase.empty() && key.document_geometry_id != 0U;
    if (phased) {
        if (const PhaseTexturePool::Slot* slot = impl_->phases.find(key)) {
            ++impl_->stats.hits;
            return CachedPathTexture{slot->texture.get(), slot->extent};
        }
    }
    ++impl_->stats.misses;

    if (key.width == 0U || key.height == 0U || key.scale_milli == 0U) {
        return std::unexpected(PathTextureError::invalid_request);
    }
    const std::uint32_t extent_width = ceil_scale(key.width, key.scale_milli);
    const std::uint32_t extent_height = ceil_scale(key.height, key.scale_milli);
    if (extent_width == 0U || extent_height == 0U || extent_width > kMaxRasterExtent ||
        extent_height > kMaxRasterExtent) {
        return std::unexpected(PathTextureError::invalid_request);
    }

    const std::uint64_t entry_bytes =
        static_cast<std::uint64_t>(extent_width) * extent_height * kBytesPerPixel;
    if (entry_bytes > impl_->config.max_bytes) {
        return std::unexpected(PathTextureError::entry_too_large);
    }

    const rhi::Extent2D extent{extent_width, extent_height};
    PhaseTexturePool::Slot* const slot =
        phased ? impl_->phases.prepare(key, extent, entry_bytes) : nullptr;
    return impl_->rasterize_and_upload(key, shapes, extent, dash_phase, slot);
}

void PathTextureCache::set_gpu_rasterizer(GpuPathRasterizer* gpu, RasterRouteConfig route) {
    set_path_renderer(gpu, route);
}

void PathTextureCache::set_path_renderer(PathRenderer* gpu, RasterRouteConfig route) {
    if (impl_->gpu != nullptr && impl_->gpu != gpu) {
        impl_->gpu->discard_pending();
        impl_->gpu_pending.clear();
    }
    impl_->gpu = gpu;
    impl_->route = route;
}

std::expected<void, PathTextureError> PathTextureCache::flush_gpu() {
    if (!impl_->submit_pending()) {
        return std::unexpected(PathTextureError::rasterize_failed);
    }
    return {};
}

void PathTextureCache::end_frame() {
    (void)impl_->submit_pending();
    if (impl_->gpu != nullptr) {
        impl_->gpu->collect();
    }
    impl_->phases.end_epoch();
    // A texture whose GPU copy was submitted this frame is kept until the next one.
    std::erase_if(impl_->retired, [&](Impl::Retired& parked) {
        if (parked.gpu_inflight) {
            parked.gpu_inflight = false;
            return false;
        }
        return true;
    });
}

void PathTextureCache::advance_frame(std::uint32_t older_frames_running) {
    (void)impl_->submit_pending();
    if (impl_->gpu != nullptr) {
        impl_->gpu->collect();
    }
    // The phase pool assumes only the frame just submitted is unfinished at its boundary.
    if (older_frames_running == 0U) {
        impl_->phases.end_epoch();
    }
    const std::uint64_t now = impl_->frame++;
    std::erase_if(impl_->retired, [&](const Impl::Retired& parked) {
        return parked.frame + older_frames_running < now;
    });
}

void PathTextureCache::invalidate_all() {
    impl_->clear_entries();
    ++impl_->stats.invalidations;
}

void PathTextureCache::notify_device_lost() {
    impl_->clear_entries();
    impl_->device_lost = true;
    ++impl_->stats.invalidations;
}

std::uint64_t PathTextureCache::generation() const {
    return impl_->generation;
}

std::uint32_t PathTextureCache::entry_count() const {
    return static_cast<std::uint32_t>(impl_->entries.size());
}

std::uint64_t PathTextureCache::byte_count() const {
    return impl_->bytes;
}

PathTextureCache::Stats PathTextureCache::stats() const {
    Stats stats = impl_->stats;
    stats.entries = static_cast<std::uint32_t>(impl_->entries.size());
    stats.bytes = impl_->bytes;
    stats.retired = static_cast<std::uint32_t>(impl_->retired.size());
    stats.phase_textures = static_cast<std::uint32_t>(impl_->phases.size());
    stats.phase_bytes = impl_->phases.bytes();
    const auto documents = impl_->documents.stats();
    stats.gpu_documents_encoded = documents.misses;
    stats.gpu_document_hits = documents.hits;
    return stats;
}

} // namespace tessera::rendering::path

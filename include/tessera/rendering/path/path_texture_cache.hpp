// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/path/gpu_path_rasterizer.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/rendering/path/path_renderer.hpp"
#include "tessera/rendering/path/path_texture_key.hpp"
#include "tessera/rendering/path/raster_route.hpp"
#include "tessera/rendering/rhi/device.hpp"

#include <cstdint>
#include <expected>
#include <memory>
#include <span>

namespace tessera::rendering::path {

struct PathTextureCacheConfig {
    // Bounded LRU. Both bounds are enforced exactly: the cache never holds more entries than
    // `max_entries` nor more pixel bytes than `max_bytes` (RGBA8: width*height*4 per entry), except
    // transiently while one entry is being created. A single raster larger than `max_bytes` is
    // rejected with `entry_too_large` instead of flushing the cache on every request.
    std::uint32_t max_entries = 64;
    std::uint64_t max_bytes = 32ULL * 1024ULL * 1024ULL; // 32 MiB default bound

    // Upload format. Use R8G8B8A8Unorm when drawing into a UNORM target (the deterministic
    // golden path keeps the raster bytes unchanged) and R8G8B8A8Srgb when drawing into an sRGB
    // target (D2): sampling decodes to linear and the sRGB attachment re-encodes, so the stored
    // encoded bytes round-trip instead of being encoded twice.
    rhi::TextureFormat format = rhi::TextureFormat::R8G8B8A8Unorm;
    rhi::Filter filter = rhi::Filter::Linear;
    rhi::AddressMode address = rhi::AddressMode::ClampToEdge;
};

struct CachedPathTexture {
    rhi::Texture* texture = nullptr;
    // Size of the uploaded raster (`key.width * scale` x `key.height * scale`, rounded up).
    rhi::Extent2D extent;
};

enum class PathTextureError : std::uint8_t {
    invalid_request = 0, // zero size/scale, scaled extent overflow, invalid path or paint
    entry_too_large,     // one raster exceeds `max_bytes`, so it can never be cached
    device_lost,         // the device reported Lost; the cache was invalidated
    rasterize_failed,    // the PathRasterizer backend failed
    upload_failed,       // the device could not create the texture
};

// Uploads PathRasterizer output into RHI textures and keeps them in a bounded LRU.
//
// Contract:
// - `acquire()` returns a cached texture on a hit (no rasterizer call, no device call, no
//   allocation) and rasterizes + uploads once on a miss.
// - The returned pointer is stable until a frame boundary (`advance_frame()` or `end_frame()`)
//   releases it after its eviction, or until `invalidate_all()` / a device loss. Eviction parks the
//   texture, however many a frame evicts, so a frame that draws more than the bounds hold stays
//   valid; the parked ones are outside `bytes` until a boundary destroys them.
// - Eviction is deterministic: least-recently-used first (a hit moves an entry to the front, a
//   miss appends at the front), so a fixed request sequence always evicts the same entries.
// - A dashed document whose phase moves (`dash_phase` given, same `document_geometry_id`, another
//   key than last time) leaves the LRU alone: its phases rotate through a few textures of their
//   own, each written again only after the frame that drew it finished. They are bounded by half of
//   each LRU bound; past that, or for a geometry's first phase, the LRU serves the key.
// - Device loss (D7): the cache polls `Device::status()`. On `Lost` it drops every texture through
//   the RHI and returns `device_lost`; after the device returns to `Ready` the observed
//   `generation()` bumps and the next acquire re-rasterizes. Callers that see the loss themselves
//   should call `notify_device_lost()` before `Device::recover()`, because recovery refuses while
//   lost-generation resources are still alive.
// - Not thread-safe; one instance per rendering thread, like the rest of the renderer.
class PathTextureCache {
public:
    struct Stats {
        std::uint64_t hits = 0;           // acquire() served from the cache
        std::uint64_t misses = 0;         // acquire() with no entry (including failed uploads)
        std::uint64_t evictions = 0;      // entries dropped to stay inside the bounds
        std::uint64_t rasterizations = 0; // PathRasterizer calls
        std::uint64_t uploads = 0;        // rhi::Texture creations
        std::uint64_t invalidations = 0;  // loss/notify/invalidate_all events
        std::uint64_t gpu_rasterizations =
            0; // misses queued on the GPU rasterizer (not in `rasterizations`)
        std::uint64_t gpu_fallbacks = 0; // GPU route chosen but refused (too dense, device error)
        std::uint64_t gpu_documents_encoded = 0; // geometry encodings for the GPU route
        std::uint64_t gpu_document_hits = 0;     // GPU rasters that reused an encoded document
        std::uint32_t entries = 0;
        std::uint32_t retired = 0; // evicted textures parked until a frame boundary
        std::uint64_t bytes = 0;   // sum of entry pixel bytes
        // Moving dash phases (see the contract above): rasters written into a texture an earlier
        // phase used, and the textures held for them outside `entries`/`bytes`.
        std::uint64_t phase_reuses = 0;
        std::uint32_t phase_textures = 0;
        std::uint64_t phase_bytes = 0;
    };

    PathTextureCache(rhi::Device& device, PathRasterizer& rasterizer,
                     PathTextureCacheConfig config = {});
    ~PathTextureCache();

    PathTextureCache(const PathTextureCache&) = delete;
    PathTextureCache& operator=(const PathTextureCache&) = delete;
    PathTextureCache(PathTextureCache&&) = delete;
    PathTextureCache& operator=(PathTextureCache&&) = delete;

    // Serves `key` from the cache, or rasterizes `shape` at the key's scale and uploads it. `shape`
    // is ignored on a hit, so callers may pass a cheap placeholder then; use
    // `make_path_texture_key()` to build keys so the signature and geometry stay consistent.
    [[nodiscard]] std::expected<CachedPathTexture, PathTextureError>
    acquire(const PathTextureKey& key, const PathShape& shape,
            std::span<const float> dash_phase = {});

    // Composites several shapes in one raster + one upload: used for a whole decoded SVG document
    // (one texture per document/size/scale) instead of one texture per shape. Hit, eviction, bounds
    // and D7 generation handling are identical to the single-shape form. `dash_phase` holds one
    // entry per shape for the GPU document route: the document's encoded dash offsets are grounded,
    // so an animated phase reuses the encoding (issue #1322).
    [[nodiscard]] std::expected<CachedPathTexture, PathTextureError>
    acquire(const PathTextureKey& key, std::span<const PathShape> shapes,
            std::span<const float> dash_phase = {});

    // Routes large rasters to the GPU rasterizer (ADR-071) instead of ThorVG. `gpu` is not owned
    // and must outlive the cache; nullptr (the default) keeps every miss on the CPU. The policy
    // (`choose_raster_route`) keeps small icons and dense scenes on the CPU, and any GPU refusal
    // falls back to the CPU for that request, so a hit or a miss never fails because of the GPU.
    //
    // A GPU miss returns a texture whose pixels do not exist until `flush_gpu()` has submitted the
    // batch: call it once per frame after the last `acquire()` and before submitting the draw list
    // that samples the textures. `end_frame()` flushes anything left, so a forgotten call costs a
    // frame of transparent textures, not a dangling one.
    void set_gpu_rasterizer(GpuPathRasterizer* gpu, RasterRouteConfig route = {});

    // The same, through the renderer seam (path_renderer.hpp): any PathRenderer the cache can
    // enqueue textures into. `set_gpu_rasterizer` is this with the compute implementation.
    void set_path_renderer(PathRenderer* renderer, RasterRouteConfig route = {});

    // Submits the queued GPU rasters in one command list and returns without waiting. On failure
    // the queued entries are dropped from the cache, so the next acquire() rasterizes them on the
    // CPU.
    [[nodiscard]] std::expected<void, PathTextureError> flush_gpu();

    // Frame boundary with the GPU idle: destroys every evicted texture. Call only after the
    // commands that used this cache's textures have been submitted and are no longer in flight.
    void end_frame();

    // The same boundary for a driver that does not wait for the GPU: call it after each frame is
    // submitted, with the number of frames submitted before that one which are still running
    // (across every window sharing the cache; frames finish in submission order). It destroys the
    // textures evicted by frames older than all of the running ones and keeps the rest.
    void advance_frame(std::uint32_t older_frames_running);

    // Drops every entry (textures are destroyed through the RHI). Call before Device::recover().
    void invalidate_all();

    // Explicit loss hook for callers that observe DeviceStatus::Lost outside acquire(). Drops every
    // entry and marks the current generation lost; `generation()` bumps once Ready is observed.
    void notify_device_lost();

    // Observed device generation: starts at 0 and increments on every Lost -> Ready transition.
    [[nodiscard]] std::uint64_t generation() const;

    [[nodiscard]] std::uint32_t entry_count() const;
    [[nodiscard]] std::uint64_t byte_count() const;
    [[nodiscard]] Stats stats() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace tessera::rendering::path

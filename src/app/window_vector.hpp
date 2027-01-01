// SPDX-License-Identifier: MIT
//
// The vector (SVG) stack one `WindowDevice` group paints through: the decoded-document cache, the
// uploaded-texture cache with its ThorVG rasterizer, and the GPU compute rasterizer that takes the
// large rasters (ADR-071). It is created against the device and the swapchain format, so it is
// shared by every window of the group and released with the other per-device caches.
//
// Frame protocol, owned by `WindowHost::Impl::render_and_present`:
//   1. paint_scene()  draws acquire textures; a GPU-routed miss is queued, not yet rasterized
//   2. flush()        submits the queued rasters in one command list, before the draw list
//   3. submit         the frame's own command list
//   4. end_frame()    collects finished rasters and destroys textures evicted by finished frames
//
// Everything here runs on the UI thread and never waits on the GPU.

#pragma once

#include "tessera/rendering/path/gpu_path_rasterizer.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/rendering/path/path_texture_cache.hpp"
#include "tessera/rendering/path/svg_document_cache.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"

#include <cstdint>
#include <memory>

namespace tessera::app::detail {

namespace rhi = tessera::rendering::rhi;

class VectorStack final {
public:
    // `format` is the swapchain format: UNORM keeps the raster bytes, sRGB needs an sRGB upload so
    // sampling and target encoding round-trip. The bundles are borrowed. A build without an SVG
    // backend, no bundle (and no `want_paths`), or a device that cannot create the caches leaves
    // `available()` false and the sink's vector/path draws stay no-ops. `want_paths` (issue #1723)
    // builds the stack for foreign path draws even with no asset bundle.
    // `allow_gpu` false keeps every raster on ThorVG: a capture feeds goldens, and those are the
    // CPU rasterizer's bytes only.
    // `gpu_descs` are the backend's compute pipelines for the GPU rasterizer (the Vulkan SPIR-V set
    // or the WebGPU WGSL set), so this stack names no backend.
    VectorStack(rhi::Device& device, rhi::TextureFormat format,
                const ui::assets::AssetBundle* assets,
                const ui::assets::ComposedAssetBundle* bundles,
                const rendering::path::GpuPathPipelineDescs& gpu_descs, bool allow_gpu = true,
                bool want_paths = false);

    VectorStack(const VectorStack&) = delete;
    VectorStack& operator=(const VectorStack&) = delete;

    [[nodiscard]] bool available() const noexcept {
        return textures_ != nullptr;
    }
    // True when large rasters go to the GPU rasterizer (the device can run it).
    [[nodiscard]] bool gpu_route() const noexcept {
        return gpu_ != nullptr;
    }

    // The stack's CPU rasterizer, for a capture lending its device to texture-owning content
    // (frame_capture.cpp). Null when the stack built none.
    [[nodiscard]] rendering::path::PathRasterizer* rasterizer() noexcept {
        return rasterizer_.get();
    }

    // The sink configuration; `device_scale` is the window's, read per frame.
    [[nodiscard]] ui::paint::VectorPaintConfig config(float device_scale);

    // Submits the queued GPU rasters. Call after the last paint draw and before the draw list.
    void flush();
    // Frame boundary, after a submit. `older_frames_running` counts the frames of every window
    // submitted before this one that are still running; textures they may sample stay parked.
    void end_frame(std::uint32_t older_frames_running);

    // Destroys every evicted texture. Call only with no submitted frame still in flight.
    void release_retired();

    [[nodiscard]] rendering::path::PathTextureCache::Stats stats() const;

private:
    const ui::assets::AssetBundle* assets_ = nullptr;
    const ui::assets::ComposedAssetBundle* bundles_ = nullptr;
    std::unique_ptr<rendering::path::PathRasterizer> rasterizer_;
    rendering::path::SvgDocumentCache documents_;
    // Declared before the cache that borrows it, so it is destroyed after it.
    std::unique_ptr<rendering::path::GpuPathRasterizer> gpu_;
    std::unique_ptr<rendering::path::PathTextureCache> textures_;
};

} // namespace tessera::app::detail

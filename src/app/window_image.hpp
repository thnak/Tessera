// SPDX-License-Identifier: MIT
//
// The raster-image stack one `WindowDevice` group paints through (issue #1299): the decode cache
// (one stb/libjpeg/libwebp decode per content hash and target) and the texture cache (one upload
// per content/identity), both created against the device and the swapchain format so every window
// of the group shares them. The image analogue of `VectorStack`; unlike it there is no GPU pipeline
// and no per-frame flush, because decoding and uploading happen on the cache's own acquire path.
//
// Everything here runs on the UI thread and never waits on the GPU.

#pragma once

#include "tessera/rendering/image/image_decode_cache.hpp"
#include "tessera/rendering/image/image_texture_cache.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/ui/assets/asset_bundle.hpp"
#include "tessera/ui/paint/async_image_decode.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"

#include <cstdint>
#include <functional>
#include <memory>

namespace tessera::runtime {
class CompletionQueue;
class IoTaskExecutor;
class ReactivationPrefetcher;
class RuntimeLoop;
class WorkerIoExecutor;
} // namespace tessera::runtime

namespace tessera::app::detail {

namespace rhi = tessera::rendering::rhi;

class ImageStack final {
public:
    // `format` is the swapchain format: the same UNORM/sRGB rule the vector stack uses, so authored
    // PNG/JPEG/WebP bytes round-trip. The bundle is borrowed and may be null (an app whose images
    // are all network sources, #1300). A device that cannot create the texture cache leaves
    // `available()` false and image draws stay no-ops.
    //
    // `async_completions` (issue #1859) enables off-thread decode: paint misses post a decode to a
    // bounded worker pool this stack owns and show the placeholder until the completion stores it
    // and calls `async_wake` (which requests the repaint). A null queue keeps the synchronous
    // decode (the windowless frame capture path).
    ImageStack(rhi::Device& device, rhi::TextureFormat format,
               const ui::assets::AssetBundle* assets,
               runtime::CompletionQueue* async_completions = nullptr,
               std::function<void()> async_wake = {});
    ~ImageStack();

    ImageStack(const ImageStack&) = delete;
    ImageStack& operator=(const ImageStack&) = delete;

    [[nodiscard]] bool available() const noexcept {
        return textures_ != nullptr;
    }

    // The bounded decode/prefetch pool, or null when the group has no completion queue (the
    // windowless/synchronous path). Borrowed; the runtime loop publishes its health per tick.
    [[nodiscard]] runtime::IoTaskExecutor* executor() noexcept;

    // The sink configuration; `device_scale` is the window's, read per frame. Empty (null bundle)
    // when the stack is not available, so the sink's draw_image stays the documented no-op.
    [[nodiscard]] ui::paint::ImagePaintConfig config(float device_scale);

    // Prefetch on reactivation (#1859): asks the bounded background worker to warm the embedded
    // image bundle's static blob. A no-op when the stack has no bundle or no async executor, and
    // single-flight so repeated resume edges cannot queue a burst. Never wakes a frame. May
    // allocate on the first post; the device catches a failure at that boundary.
    void prefetch_assets();

    // Frame boundary, after a submit, with the older frames of any window of the group still
    // running: destroys the evicted textures no running frame can sample.
    void advance_frame(std::uint32_t older_frames_running);

    // Destroys every evicted texture. Call only with no submitted frame still in flight.
    void release_retired();

    // Memory pressure: drops the uploaded textures, which the next paint uploads again from the
    // decoded pixels. Call only between frames, with no submitted frame still in flight.
    void release_textures();

    // Opt-in decoded-image disk tier (ADR-145 decision 2, issue #1860): the host constructs the
    // concrete tier with its own `CacheStore` and moves it in. Off by default, so a stack that does
    // not call this behaves exactly as before (and the goldens are unchanged). Passing null
    // detaches. The stack owns the tier and destroys it before the decode cache, so a late disk
    // completion never touches a destroyed cache.
    void set_disk_tier(std::unique_ptr<rendering::image::DecodeDiskTier> tier);

private:
    const ui::assets::AssetBundle* assets_ = nullptr;
    rhi::TextureFormat format_ = rhi::TextureFormat::R8G8B8A8Unorm;
    // Declared before the texture cache that borrows the decode cache.
    std::unique_ptr<rendering::image::ImageDecodeCache> decoded_;
    // Declared after `decoded_`, so it is destroyed before the cache it populates (ADR-145);
    // borrowed by the cache only while both are alive.
    std::unique_ptr<rendering::image::DecodeDiskTier> disk_tier_;
    std::unique_ptr<rendering::image::ImageTextureCache> textures_;
    // The decode worker pool outlives the decoder that posts to it and dies before `decoded_`.
    std::unique_ptr<runtime::WorkerIoExecutor> async_executor_;
    // Borrows `async_executor_` and `assets_`; declared after the executor so it cancels and dies
    // before the pool joins.
    std::unique_ptr<runtime::ReactivationPrefetcher> prefetcher_;
    // Borrows `decoded_` and `async_executor_`; declared last so it dies first.
    std::unique_ptr<ui::paint::AsyncImageDecoder> async_;
};

// The stack a `WindowDevice` paints through. When `completions` is non-null the stack owns a
// bounded background worker pool that decodes off the UI thread; `loop` supplies the wake that
// requests the frame after a decode lands (null for a caller without a loop) and `repaint`
// damages the windows that show images.
[[nodiscard]] std::unique_ptr<ImageStack>
make_image_stack(rhi::Device& device, rhi::TextureFormat format,
                 const ui::assets::AssetBundle* assets, runtime::CompletionQueue* completions,
                 runtime::RuntimeLoop* loop, std::function<void()> repaint);

} // namespace tessera::app::detail

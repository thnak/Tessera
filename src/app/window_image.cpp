// SPDX-License-Identifier: MIT

#include "tessera/runtime/reactivation_prefetch.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/runtime/worker_io_executor.hpp"
#include "window_image.hpp"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>
#include <utility>

namespace tessera::app::detail {

namespace {

// The same bounds the per-node paint caches use: a window keeps a few dozen images resident,
// bounded by entries and bytes so a gallery of large photos cannot grow the cache without limit.
constexpr std::uint32_t kMaxDecodeEntries = 64;
constexpr std::uint64_t kMaxDecodeBytes = 32ULL * 1024ULL * 1024ULL;
constexpr std::uint32_t kMaxTextureEntries = 64;
constexpr std::uint64_t kMaxTextureBytes = 64ULL * 1024ULL * 1024ULL;

} // namespace

ImageStack::ImageStack(rhi::Device& device, rhi::TextureFormat format,
                       const ui::assets::AssetBundle* assets,
                       runtime::CompletionQueue* async_completions,
                       std::function<void()> async_wake)
    : assets_(assets),
      format_(format) {
    // A null bundle still gets the caches: network images (#1300) decode through them, and an
    // asset source then simply fails as missing.
    rendering::image::ImageTextureCacheConfig config;
    config.max_entries = kMaxTextureEntries;
    config.max_bytes = kMaxTextureBytes;
    // D2 rule (same as the vector path): UNORM for UNORM targets keeps the authored bytes and
    // deterministic goldens; sRGB for sRGB targets so sampling and the attachment round-trip.
    config.format = format;
    try {
        rendering::image::ImageDecodeCacheConfig decode_config;
        decode_config.max_entries = kMaxDecodeEntries;
        decode_config.max_bytes = kMaxDecodeBytes;
        decoded_ = std::make_unique<rendering::image::ImageDecodeCache>(decode_config);
        textures_ = std::make_unique<rendering::image::ImageTextureCache>(device, config);
        if (assets_ != nullptr) {
            // The bundle is static data, so each picture is hashed once and not on every paint.
            const std::span<const std::byte> blob = assets_->data();
            decoded_->set_immutable_region(
                {reinterpret_cast<const std::uint8_t*>(blob.data()), blob.size()});
        }
        if (async_completions != nullptr) {
            // Only the background lane is used (decode is deferred work); keep the unused
            // interactive lane at its smallest allowed pool. The completion lands on the shared
            // queue the loop drains, at Visible so a decoded image is painted promptly.
            runtime::WorkerIoExecutor::Config executor_config;
            executor_config.max_in_flight = 1;
            executor_config.workers = 1;
            executor_config.background_max_in_flight = 4;
            executor_config.background_workers = 1;
            executor_config.background_queue_capacity = 8;
            executor_config.background_priority = runtime::CompletionPriority::Visible;
            // The decode pool's workers run OS-background priority (issue #1859): a decode is
            // deferred work and must not contend with a user-visible save on the disk.
            executor_config.use_native_background_priority = true;
            async_executor_ =
                std::make_unique<runtime::WorkerIoExecutor>(*async_completions, executor_config);
            // Decoded off the UI thread into the same cache; the completion wakes one frame.
            ui::paint::AsyncImageDecoder::Config async_config;
            async_config.max_pending = 4;
            async_ = std::make_unique<ui::paint::AsyncImageDecoder>(
                *async_executor_, *decoded_, async_config, std::move(async_wake));
            // Reactivation prefetch (#1859) shares the bounded background lane the decode uses:
            // the image bundle's static blob is the app's largest embedded asset, and warming it
            // after an occlusion avoids faulting it in through the first post-resume paints.
            if (assets_ != nullptr && !assets_->data().empty()) {
                prefetcher_ = std::make_unique<runtime::ReactivationPrefetcher>(*async_executor_);
                if (!prefetcher_->add_range(assets_->data())) {
                    // The bundle is past the prefetcher's byte bound: keep no half registration.
                    prefetcher_.reset();
                }
            }
        }
    } catch (const std::exception&) {
        prefetcher_.reset();
        async_.reset();
        async_executor_.reset();
        decoded_.reset();
        textures_.reset();
        return;
    }
}

// Out of line so `WorkerIoExecutor` is complete when the `unique_ptr` member is destroyed.
ImageStack::~ImageStack() = default;

runtime::IoTaskExecutor* ImageStack::executor() noexcept {
    return async_executor_.get();
}

std::unique_ptr<ImageStack> make_image_stack(rhi::Device& device, rhi::TextureFormat format,
                                             const ui::assets::AssetBundle* assets,
                                             runtime::CompletionQueue* completions,
                                             runtime::RuntimeLoop* loop,
                                             std::function<void()> repaint) {
    // A completion runs on the UI thread during the loop's drain. The frame request alone presents
    // nothing: no node changed, so the caller also damages what may show the image.
    auto wake = [loop, repaint = std::move(repaint)] {
        if (loop != nullptr) {
            loop->request_frame();
        }
        if (repaint) {
            repaint();
        }
    };
    // Without a loop nothing drains the completion queue, so stay synchronous.
    return std::make_unique<ImageStack>(device, format, assets,
                                        loop != nullptr ? completions : nullptr, std::move(wake));
}

void ImageStack::prefetch_assets() {
    if (prefetcher_ != nullptr) {
        (void)prefetcher_->request();
    }
}

void ImageStack::set_disk_tier(std::unique_ptr<rendering::image::DecodeDiskTier> tier) {
    if (decoded_ == nullptr) {
        return;
    }
    // Detach the old tier first so a replacement cannot briefly be reached through a stale
    // pointer; destroying it cancels its in-flight reads before the new one is installed.
    decoded_->set_disk_tier(nullptr);
    disk_tier_ = std::move(tier);
    decoded_->set_disk_tier(disk_tier_.get());
}

ui::paint::ImagePaintConfig ImageStack::config(float device_scale) {
    ui::paint::ImagePaintConfig config;
    if (textures_ == nullptr) {
        return config;
    }
    config.bundle = assets_;
    config.decoded = decoded_.get();
    config.textures = textures_.get();
    config.device_scale = device_scale;
    config.texture_format = format_;
    config.async = async_.get();
    return config;
}

void ImageStack::advance_frame(std::uint32_t older_frames_running) {
    if (textures_ != nullptr) {
        textures_->advance_frame(older_frames_running);
    }
}

void ImageStack::release_retired() {
    if (textures_ != nullptr) {
        textures_->end_frame();
    }
}

void ImageStack::release_textures() {
    if (textures_ != nullptr) {
        textures_->evict_idle();
        textures_->end_frame();
    }
}

} // namespace tessera::app::detail

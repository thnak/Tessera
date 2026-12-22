// SPDX-License-Identifier: MIT

#include "pipeline_cache_service.hpp"
#include "tessera/appfw/net_image_host.hpp" // platform_cache_root
#include "tessera/appfw/storage_cache.hpp"
#include "tessera/hal/filesystem.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/worker_io_executor.hpp"
#include "window_internal.hpp"

#include <algorithm>
#include <exception>
#include <utility>

namespace tessera::app::detail {
namespace {

namespace rhi = tessera::rendering::rhi;

constexpr std::size_t kCacheTotalBytes = 32U * 1024U * 1024U;
constexpr std::size_t kCacheEntryBytes = 8U * 1024U * 1024U;

} // namespace

std::unique_ptr<PipelineCacheService>
PipelineCacheService::create(const Config& config, rhi::Device& device,
                             tessera::runtime::CompletionQueue& completions) noexcept {
    try {
        std::unique_ptr<PipelineCacheService> service(new PipelineCacheService());
        if (config.cache_root.empty()) {
            // No cache directory: the service still owns the optional pipelines (so a renderer can
            // be built against stable pointers), and `configure_presentation` creates them
            // synchronously exactly as before ADR-145.
            return service;
        }
        service->files_ = tessera::hal::create_native_file_system();
        if (service->files_ == nullptr) {
            return service;
        }
        // One background worker: pipeline creation is a CPU/driver call and must never contend
        // with the UI thread or with image decode (that stack owns its own pool). The interactive
        // lane stays at its smallest allowed size because this service never uses it.
        tessera::runtime::WorkerIoExecutor::Config executor_config;
        executor_config.max_in_flight = 1;
        executor_config.workers = 1;
        executor_config.background_max_in_flight = 2;
        executor_config.background_workers = 1;
        executor_config.background_queue_capacity = 16;
        executor_config.background_priority = tessera::runtime::CompletionPriority::Background;
        executor_config.use_native_background_priority = true;
        service->executor_ = std::make_unique<tessera::runtime::WorkerIoExecutor>(
            completions, std::move(executor_config));

        tessera::appfw::CacheConfig cache_config;
        cache_config.root = config.cache_root;
        cache_config.max_bytes = kCacheTotalBytes;
        cache_config.max_entries = 16;
        cache_config.max_entry_bytes = kCacheEntryBytes;
        cache_config.kinds.push_back(tessera::appfw::pipeline_cache_kind_config());
        // The root is the app's whole cache directory (`%LOCALAPPDATA%/<app>` on Windows): only the
        // `pipelines` subdirectory is this store's to index and evict.
        cache_config.flat_entries = false;
        service->store_ = std::make_unique<tessera::appfw::CacheStore>(
            std::move(cache_config), *service->executor_, *service->files_);

        tessera::appfw::PipelineCacheContext context;
        context.app_id = config.app_id;
        context.app_version = config.app_version;
        context.framework_version = config.framework_version;
        service->host_ = std::make_unique<tessera::appfw::PipelineCacheHost>(
            *service->store_, device, std::move(context));
        service->prewarm_ = std::make_unique<tessera::appfw::PipelinePrewarm>(*service->executor_);
        // Startup never waits: the read is queued here and applied when the loop drains the
        // completion, while the first frame runs cold.
        (void)service->host_->start_load();
        service->persistent_ = true;
        return service;
    } catch (const std::exception&) {
        // A cache is optional infrastructure; a refused thread or store must not fail the app.
        return nullptr;
    }
}

PipelineCacheService::~PipelineCacheService() {
    if (prewarm_ != nullptr) {
        prewarm_->cancel();
    }
    if (executor_ != nullptr) {
        (void)executor_->shutdown();
    }
}

void PipelineCacheService::configure_presentation(rhi::Device& device, rhi::TextureFormat format) {
    if (configured_) {
        if (format_ == format) {
            return;
        }
        reset_presentation();
    }
    configured_ = true;
    format_ = format;
    // The optional glass set is created synchronously even when persistence is on: the first frame
    // can legitimately use `mask-image` or `mix-blend-mode`, so the scheduler cannot know it is
    // not needed. Only the view-transition composite - impossible on a first frame, since no
    // transition can have started - is "the rest" queued for pre-warm. This conservative reading
    // keeps first-frame pixels byte-identical with and without the cache (recorded in ADR-145's
    // landing notes).
    glass_mask_ = create_optional_glass_pipeline(device, format, rhi::BlendMode::DestinationIn);
    glass_mask_out_ = create_optional_glass_pipeline(device, format, rhi::BlendMode::SourceOut);
    glass_mask_xor_ = create_optional_glass_pipeline(device, format, rhi::BlendMode::Xor);
    glass_blend_ = create_optional_glass_pipeline(device, format, rhi::BlendMode::None, true);
    const auto create_view_transition = [&device, format] {
        try {
            return device.create_pipeline(
                tessera::rendering::vulkan::view_transition_pipeline_desc(format));
        } catch (const std::exception&) {
            // A device without the second sampled target degrades circle-reveal to a cross-fade;
            // that is a missing optional pipeline, not a failure.
            return std::unique_ptr<rhi::Pipeline>{};
        }
    };
    if (!persistent_ || prewarm_ == nullptr) {
        view_transition_ = create_view_transition();
        return;
    }
    view_transition_token_ =
        prewarm_->add([create_view_transition] { return create_view_transition(); })
            .value_or(tessera::appfw::PipelinePrewarm::kInvalidToken);
    if (view_transition_token_ == tessera::appfw::PipelinePrewarm::kInvalidToken) {
        // The scheduler was cancelled by a previous release and cannot accept builds: build the
        // optional pipeline synchronously rather than leaving it absent for this generation.
        view_transition_ = create_view_transition();
    }
}

void PipelineCacheService::reset_presentation() {
    glass_mask_.reset();
    glass_mask_out_.reset();
    glass_mask_xor_.reset();
    glass_blend_.reset();
    view_transition_.reset();
    view_transition_token_ = tessera::appfw::PipelinePrewarm::kInvalidToken;
    configured_ = false;
    started_ = false;
    if (!persistent_ || prewarm_ == nullptr) {
        return;
    }
    if (prewarm_->busy()) {
        // A worker is still inside create_pipeline for the old format. Cancel and leave the
        // scheduler cancelled; the next configuration builds synchronously (above).
        prewarm_->cancel();
        return;
    }
    if (executor_ != nullptr) {
        prewarm_ = std::make_unique<tessera::appfw::PipelinePrewarm>(*executor_);
    }
}

void PipelineCacheService::on_frame_presented() {
    if (prewarm_ == nullptr) {
        return;
    }
    if (!started_) {
        // The first frame's pipelines already exist; everything queued here is "the rest".
        // It waits for the persisted blob: applying the blob destroys the driver cache object a
        // worker's build would be using, and a build before it would not profit from it. The
        // completion starts the scheduler, so a static scene needs no second present.
        started_ = true;
        host_->when_load_finished([this] {
            // `started_` is false again when the presentation was released meanwhile; the next
            // format's first present registers its own start.
            if (started_ && prewarm_ != nullptr) {
                (void)prewarm_->start_after_first_frame();
            }
        });
    }
    collect_ready();
}

void PipelineCacheService::collect_ready() {
    if (prewarm_ == nullptr || !started_) {
        return;
    }
    std::array<tessera::appfw::PipelinePrewarm::Built, 4> built;
    const std::size_t count = prewarm_->collect(built);
    for (std::size_t index = 0; index < count; ++index) {
        tessera::appfw::PipelinePrewarm::Built& ready = built[index];
        if (ready.token == view_transition_token_ && ready.pipeline != nullptr) {
            view_transition_ = std::move(ready.pipeline);
        }
    }
}

void PipelineCacheService::shutdown(rhi::Device* device) {
    if (prewarm_ != nullptr) {
        prewarm_->cancel();
        if (prewarm_->busy()) {
            // A worker is inside create_pipeline, which owns the driver pipeline cache. Serializing
            // the blob now would race it (and VkGetPipelineCacheData requires external
            // synchronization), so skip this launch's write instead of blocking the UI thread; the
            // next launch writes a blob. The build finishes into the shared scheduler state.
            if (host_ != nullptr) {
                host_->cancel_load();
            }
            return;
        }
    }
    if (host_ != nullptr && device != nullptr) {
        // Serialize now (outside the frame path) and post the write; `shutdown()` cancels the
        // read and is a no-op when the write was just scheduled.
        (void)host_->write_back();
        host_->shutdown();
    }
}

void PipelineCacheService::drain() {
    if (executor_ != nullptr) {
        (void)executor_->shutdown();
    }
}

std::size_t PipelineCacheService::pipelines_pending() const noexcept {
    return prewarm_ != nullptr ? prewarm_->pending() : 0;
}

std::unique_ptr<PipelineCacheService>
create_pipeline_cache_for_app(std::string_view app_name, std::string_view cache_directory,
                              rhi::Device& device,
                              tessera::runtime::CompletionQueue& completions) noexcept {
    PipelineCacheService::Config config;
    config.cache_root =
        !cache_directory.empty()
            ? std::string(cache_directory)
            : (app_name.empty() ? std::string{} : tessera::appfw::platform_cache_root(app_name));
    config.app_id = app_name.empty() ? "tessera-app" : std::string(app_name);
    // The device path carries no separate app version; the framework/RHI contract is the version
    // that must invalidate a blob. An app that versions its own content wires
    // appfw::PipelineCacheHost with a full PipelineCacheContext.
    config.framework_version = "rhi-" + std::to_string(rhi::kRhiVersionMajor) + "." +
                               std::to_string(rhi::kRhiVersionMinor);
    config.app_version = config.framework_version;
    return PipelineCacheService::create(config, device, completions);
}

void release_pipeline_cache_service(std::unique_ptr<PipelineCacheService>& service,
                                    rhi::Device* device,
                                    tessera::runtime::CompletionQueue& completions) noexcept {
    if (service == nullptr) {
        return;
    }
    service->shutdown(device);
    service->drain();
    // Apply the completions the drain posted while the device is still alive; destroying the
    // queue first would drop them, but a queued completion must never outlive the device.
    (void)completions.run(64);
    service.reset();
}

} // namespace tessera::app::detail

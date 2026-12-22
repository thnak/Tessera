// SPDX-License-Identifier: MIT
//
// The app's pipeline cache wiring for one device generation (ADR-145, issue #1860): the shared
// `CacheStore` in the platform cache directory, the background executor both the store and the
// pre-warm scheduler use, the load that starts at device creation, and the optional pipelines the
// first frame does not need.
//
// Teardown order is the contract. `shutdown()` cancels the read, schedules the final blob write and
// returns; `drain()` then runs the executor's bounded shutdown (ADR-147) so the write lands before
// the device dies. Neither calls `Device::wait_idle()`. The service must be destroyed (or drained)
// before the group's device: an abandoned worker at process exit is the one documented exception
// (ADR-147) and is not a steady-state path.
//
// Private to `src/app`: the public seams are `appfw::PipelineCacheHost` (observable lifecycle) and
// `appfw::PipelinePrewarm` (scheduling), both unit-tested without a window.

#pragma once

#include "tessera/appfw/pipeline_cache_host.hpp"
#include "tessera/appfw/pipeline_prewarm.hpp"
#include "tessera/rendering/rhi/device.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace tessera::hal {
class FileSystem;
} // namespace tessera::hal

namespace tessera::runtime {
class CompletionQueue;
class WorkerIoExecutor;
} // namespace tessera::runtime

namespace tessera::appfw {
class CacheStore;
} // namespace tessera::appfw

namespace tessera::app::detail {

class PipelineCacheService {
public:
    struct Config {
        // Empty disables the whole service (a caller with no app cache directory).
        std::string cache_root;
        std::string app_id;
        std::string app_version;
        std::string framework_version;
    };

    // Builds the store/executor/host and starts the read. Null when disabled or when the platform
    // file system or the executor could not be built; a failed cache never fails the app.
    [[nodiscard]] static std::unique_ptr<PipelineCacheService>
    create(const Config& config, tessera::rendering::rhi::Device& device,
           tessera::runtime::CompletionQueue& completions) noexcept;

    ~PipelineCacheService();

    PipelineCacheService(const PipelineCacheService&) = delete;
    PipelineCacheService& operator=(const PipelineCacheService&) = delete;

    [[nodiscard]] bool enabled() const noexcept {
        return persistent_;
    }

    // Queues the optional pipelines (glass mask/mask_out/mask_xor/blend and the view transition)
    // for the first time this format is presented. Idempotent; a caller that disables the cache
    // creates those pipelines synchronously instead.
    void configure_presentation(tessera::rendering::rhi::Device& device,
                                tessera::rendering::rhi::TextureFormat format);

    // Call once per frame after a frame presented: starts the scheduler on the first presented
    // frame (once the persisted blob was applied, if its read is still in flight) and installs a
    // finished view-transition pipeline between frames.
    void on_frame_presented();

    // Installs a finished pre-warm build without a presented frame. A static scene presents
    // nothing after its first frame, so without this the pipeline would sit finished and
    // uncollected until the next present (the one a transition needs it for). Allocation-free when
    // nothing is ready.
    void collect_ready();

    // Official optional pipeline accessors: null until pre-warm built (and installed) them.
    [[nodiscard]] tessera::rendering::rhi::Pipeline* view_transition() const noexcept {
        return view_transition_.get();
    }
    [[nodiscard]] tessera::rendering::rhi::Pipeline* glass_mask() const noexcept {
        return glass_mask_.get();
    }
    [[nodiscard]] tessera::rendering::rhi::Pipeline* glass_mask_out() const noexcept {
        return glass_mask_out_.get();
    }
    [[nodiscard]] tessera::rendering::rhi::Pipeline* glass_mask_xor() const noexcept {
        return glass_mask_xor_.get();
    }
    [[nodiscard]] tessera::rendering::rhi::Pipeline* glass_blend() const noexcept {
        return glass_blend_.get();
    }

    // Releases the optional pipelines and forgets this format (call when the presentation is
    // released). A persistent scheduler with no build in flight is recreated so the next format
    // can queue again; if a build is still running it is cancelled and the next configuration
    // builds the view transition synchronously instead.
    void reset_presentation();

    // Teardown: cancel the read, schedule the final write, return immediately.
    void shutdown(tessera::rendering::rhi::Device* device);
    // Runs the executor's bounded shutdown so the final write completes (or is abandoned at the
    // deadline). Never waits on the GPU.
    void drain();

    [[nodiscard]] appfw::PipelineCacheCounters counters() const noexcept {
        return host_ != nullptr ? host_->counters() : appfw::PipelineCacheCounters{};
    }
    // Pipelines the scheduler has not collected yet.
    [[nodiscard]] std::size_t pipelines_pending() const noexcept;

private:
    PipelineCacheService() = default;

    std::unique_ptr<tessera::hal::FileSystem> files_;
    std::unique_ptr<tessera::runtime::WorkerIoExecutor> executor_;
    std::unique_ptr<tessera::appfw::CacheStore> store_;
    std::unique_ptr<tessera::appfw::PipelineCacheHost> host_;
    std::unique_ptr<tessera::appfw::PipelinePrewarm> prewarm_;
    bool persistent_ = false;
    bool configured_ = false;
    bool started_ = false;
    tessera::rendering::rhi::TextureFormat format_ =
        tessera::rendering::rhi::TextureFormat::R8G8B8A8Unorm;
    using Token = tessera::appfw::PipelinePrewarm::Token;
    Token view_transition_token_ = tessera::appfw::PipelinePrewarm::kInvalidToken;
    std::unique_ptr<tessera::rendering::rhi::Pipeline> view_transition_;
    std::unique_ptr<tessera::rendering::rhi::Pipeline> glass_mask_;
    std::unique_ptr<tessera::rendering::rhi::Pipeline> glass_mask_out_;
    std::unique_ptr<tessera::rendering::rhi::Pipeline> glass_mask_xor_;
    std::unique_ptr<tessera::rendering::rhi::Pipeline> glass_blend_;
};

// Composition helpers for `WindowDevice` (kept here so the driver file stays under its size
// budget). `cache_directory` empty means `platform_cache_root(app_name)`; an empty app name
// disables persistence but still builds the optional pipelines synchronously.
[[nodiscard]] std::unique_ptr<PipelineCacheService>
create_pipeline_cache_for_app(std::string_view app_name, std::string_view cache_directory,
                              tessera::rendering::rhi::Device& device,
                              tessera::runtime::CompletionQueue& completions) noexcept;

// Shutdown + bounded executor drain + delivery of the completions the drain posted, while the
// device is alive. Never calls `Device::wait_idle()`.
void release_pipeline_cache_service(std::unique_ptr<PipelineCacheService>& service,
                                    tessera::rendering::rhi::Device* device,
                                    tessera::runtime::CompletionQueue& completions) noexcept;

} // namespace tessera::app::detail

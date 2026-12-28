// SPDX-License-Identifier: MIT
//
// The app's pipeline cache wiring for one device generation (ADR-145, issue #1860): the shared
// `CacheStore` in the platform cache directory, the background executor both the store and the
// pre-warm scheduler use, the load that starts at device creation, and the optional pipelines the
// first frame does not need.
//
// Teardown order is the contract. `shutdown()` cancels the read, schedules the final blob write and
// returns; `drain()` then runs the executor's bounded shutdown (ADR-147) so the write lands before
// the device dies. Neither calls `Device::wait_idle()`. The service must be destroyed before the
// group's device. A device that is replaced while the app runs must not wait for the worker at
// all: `RetiredDevices` (device_retirement.hpp) keeps the pair alive until the worker is done.
//
// Private to `src/app`: the public seams are `appfw::PipelineCacheHost` (observable lifecycle) and
// `appfw::PipelinePrewarm` (scheduling), both unit-tested without a window.

#pragma once

#include "tessera/appfw/pipeline_cache_host.hpp"
#include "tessera/appfw/pipeline_prewarm.hpp"
#include "tessera/rendering/gpu/glass_blur.hpp"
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

    // Queues the two transition pipelines (root composite and shared-element group), which no first
    // frame can need, for the first time this format is
    // presented. Idempotent; a caller that disables the cache creates those pipelines synchronously
    // instead.
    void configure_presentation(tessera::rendering::rhi::Device& device,
                                tessera::rendering::rhi::TextureFormat format);

    // Call once per frame after a frame presented: starts the scheduler on the first presented
    // frame (once the persisted blob was applied, if its read is still in flight) and installs a
    // finished transition pipeline between frames.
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
    [[nodiscard]] tessera::rendering::rhi::Pipeline* shared_element() const noexcept {
        return shared_element_.get();
    }
    // Lets a renderer ask for the optional glass pipelines; each is built when first asked for.
    void attach_optional_glass(tessera::rendering::gpu::GlassPipelines& set) noexcept {
        set.build = &build_optional_glass;
        set.owner = this;
    }

    // Releases the optional pipelines and forgets this format (call when the presentation is
    // released). A persistent scheduler with no build in flight is recreated so the next format
    // can queue again; if a build is still running it is cancelled and the next configuration
    // builds the transition pipelines synchronously instead.
    void reset_presentation();

    // Teardown: cancel the read, schedule the final write, return immediately. Idempotent.
    void shutdown(tessera::rendering::rhi::Device* device);
    // True when no worker runs or holds a task, so drain() returns without waiting.
    [[nodiscard]] bool idle() const;
    // Runs the executor's bounded shutdown (at most kDrainDeadlineSeconds) so the final write
    // completes. False: a worker is stuck and was abandoned, so it still uses this service and the
    // device; neither may be destroyed. Never waits on the GPU.
    static constexpr double kDrainDeadlineSeconds = 0.5;
    bool drain();

    [[nodiscard]] appfw::PipelineCacheCounters counters() const noexcept {
        return host_ != nullptr ? host_->counters() : appfw::PipelineCacheCounters{};
    }
    // Pipelines the scheduler has not collected yet.
    [[nodiscard]] std::size_t pipelines_pending() const noexcept;

private:
    PipelineCacheService() = default;
    void create_prewarm();
    static tessera::rendering::rhi::Pipeline*
    build_optional_glass(void* self, tessera::rendering::gpu::OptionalGlassPipeline which);

    std::unique_ptr<tessera::hal::FileSystem> files_;
    std::unique_ptr<tessera::runtime::WorkerIoExecutor> executor_;
    std::unique_ptr<tessera::appfw::CacheStore> store_;
    std::unique_ptr<tessera::appfw::PipelineCacheHost> host_;
    std::unique_ptr<tessera::appfw::PipelinePrewarm> prewarm_;
    bool persistent_ = false;
    bool shut_down_ = false;
    bool configured_ = false;
    bool started_ = false;
    tessera::rendering::rhi::TextureFormat format_ =
        tessera::rendering::rhi::TextureFormat::R8G8B8A8Unorm;
    using Token = tessera::appfw::PipelinePrewarm::Token;
    tessera::rendering::rhi::Device* device_ = nullptr; // set by configure_presentation
    std::array<bool, 4> glass_tried_{};                 // one build attempt per pipeline
    Token view_transition_token_ = tessera::appfw::PipelinePrewarm::kInvalidToken;
    Token shared_element_token_ = tessera::appfw::PipelinePrewarm::kInvalidToken;
    std::unique_ptr<tessera::rendering::rhi::Pipeline> view_transition_;
    std::unique_ptr<tessera::rendering::rhi::Pipeline> shared_element_;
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

// Teardown at the end of the group: shutdown, bounded drain and delivery of the completions the
// drain posted, while the device is alive. Never calls `Device::wait_idle()`. When a worker had to
// be abandoned, the service and the device are given up (leaked at process exit) rather than freed
// under it.
void release_pipeline_cache_service(std::unique_ptr<PipelineCacheService>& service,
                                    std::unique_ptr<tessera::rendering::rhi::Device>& device,
                                    tessera::runtime::CompletionQueue& completions) noexcept;

} // namespace tessera::app::detail

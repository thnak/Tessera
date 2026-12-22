// SPDX-License-Identifier: MIT
//
// The window driver's pipeline cache wiring (ADR-145, issue #1860) over the null device and a
// scratch cache directory. The state machines underneath are unit-tested on a manual executor
// (`appfw_pipeline_cache_host`, `appfw_pipeline_prewarm`); this covers what only the composition
// decides. `drain()` joins the real worker, so no negative check depends on timing.

#include "device_retirement.hpp"
#include "pipeline_cache_service.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/testing/err_stream.hpp"

#include <atomic>
#include <chrono>
#include <expected>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace {

namespace fs = std::filesystem;
namespace rhi = tessera::rendering::rhi;
using tessera::app::detail::PipelineCacheService;
using tessera::runtime::CompletionQueue;

int failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "pipeline_cache_service: " << message << "\n";
        ++failures;
    }
}

fs::path fresh_root(std::string_view name) {
    const fs::path root = fs::path(TESSERA_PIPELINE_CACHE_SCRATCH_DIR) / name;
    fs::remove_all(root);
    fs::create_directories(root);
    return root;
}

std::unique_ptr<PipelineCacheService> create_service(const fs::path& root, rhi::Device& device,
                                                     CompletionQueue& completions) {
    PipelineCacheService::Config config;
    config.cache_root = root.string();
    config.app_id = "service-test";
    config.app_version = "1";
    config.framework_version = "1";
    return PipelineCacheService::create(config, device, completions);
}

// The cache root is the app's whole cache directory. More loose files than the store's entry bound
// must all survive a launch: they are not cache entries.
void a_launch_never_deletes_the_apps_own_files() {
    constexpr int kFiles = 40;
    const fs::path root = fresh_root("foreign-files");
    for (int index = 0; index < kFiles; ++index) {
        std::ofstream(root / ("app-file-" + std::to_string(index) + ".json")) << "{}";
    }
    CompletionQueue completions;
    auto device = tessera::rendering::null::create_null_device({});
    auto service = create_service(root, *device, completions);
    expect(service != nullptr && service->enabled(), "the persistent service was created");
    if (service == nullptr) {
        return;
    }
    service->drain();
    int kept = 0;
    for (int index = 0; index < kFiles; ++index) {
        kept += fs::exists(root / ("app-file-" + std::to_string(index) + ".json")) ? 1 : 0;
    }
    expect(kept == kFiles, "every file directly in the app cache root survives the scan");
}

// Applying the persisted blob destroys the driver cache object, so no build may run on the worker
// while the read's completion is still to be delivered.
void prewarm_never_builds_while_the_blob_read_is_pending() {
    CompletionQueue completions;
    auto device = tessera::rendering::null::create_null_device({});
    auto service = create_service(fresh_root("prewarm-order"), *device, completions);
    expect(service != nullptr, "the service was created");
    if (service == nullptr) {
        return;
    }
    service->configure_presentation(*device, rhi::TextureFormat::R8G8B8A8Unorm);
    // Wait for the scan and the read to leave the worker (their completions stay queued here), so
    // the lane has room and a build posted by the present below would be accepted.
    for (int round = 0; round < 10000 && completions.size() < 2; ++round) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    expect(completions.size() == 2, "the scan and the read finished, undelivered");
    service->on_frame_presented();
    // Joins the worker: whatever the first present posted has run.
    service->drain();
    service->collect_ready();
    expect(service->view_transition() == nullptr && service->pipelines_pending() == 2,
           "the first present posts no build while the read is pending");
}

// One present only (a static scene): the read's completion alone must start the pre-warm.
void prewarm_starts_when_the_read_finishes_without_another_present() {
    CompletionQueue completions;
    auto device = tessera::rendering::null::create_null_device({});
    auto service = create_service(fresh_root("prewarm-static"), *device, completions);
    expect(service != nullptr, "the service was created");
    if (service == nullptr) {
        return;
    }
    service->configure_presentation(*device, rhi::TextureFormat::R8G8B8A8Unorm);
    service->on_frame_presented();
    expect(service->view_transition() == nullptr && service->shared_element() == nullptr,
           "no transition pipeline is built on the UI thread");
    // Bounded pump of the real worker (at most ten seconds); it normally ends in a few rounds. Only
    // the completions run: nothing asks the service, as in a window that is idle.
    for (int round = 0; round < 10000 && service->pipelines_pending() != 0; ++round) {
        (void)completions.run(64);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    expect(service->view_transition() != nullptr && service->shared_element() != nullptr,
           "both pre-warmed transition pipelines were installed");
    expect(service->counters().load_miss == 1, "the read finished first (an empty cache)");
}

// The null device, except that create_pipeline() on another thread waits until released. Counts its
// own destruction and any use after it began.
class BlockingDevice final : public rhi::Device {
public:
    struct Gate {
        std::atomic<bool> entered{false};
        std::atomic<bool> open{false};
        std::atomic<bool> left{false};
        std::atomic<bool> destroyed{false};
        std::atomic<bool> destroyed_in_use{false};
    };

    explicit BlockingDevice(Gate& gate)
        : gate_(gate) {}
    ~BlockingDevice() override {
        gate_.destroyed_in_use = gate_.entered && !gate_.left;
        gate_.destroyed = true;
    }

    [[nodiscard]] rhi::Backend backend() const override {
        return inner_->backend();
    }
    std::unique_ptr<rhi::Buffer> create_buffer(const rhi::BufferDesc& desc) override {
        return inner_->create_buffer(desc);
    }
    std::unique_ptr<rhi::Texture> create_texture(const rhi::TextureDesc& desc) override {
        return inner_->create_texture(desc);
    }
    std::unique_ptr<rhi::Pipeline> create_pipeline(const rhi::PipelineDesc& desc) override {
        if (std::this_thread::get_id() != ui_thread_) {
            gate_.entered = true;
            while (!gate_.open) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
        auto pipeline = inner_->create_pipeline(desc);
        gate_.left = true;
        return pipeline;
    }
    std::unique_ptr<rhi::RenderTarget>
    create_render_target(const rhi::RenderTargetDesc& desc) override {
        return inner_->create_render_target(desc);
    }
    std::unique_ptr<rhi::CommandList> create_command_list() override {
        return inner_->create_command_list();
    }
    [[nodiscard]] std::expected<std::unique_ptr<rhi::Swapchain>, rhi::SwapchainError>
    create_swapchain(const rhi::SwapchainDesc& desc) override {
        return inner_->create_swapchain(desc);
    }
    void wait_idle() override {}
    [[nodiscard]] bool supports_dual_source_blend() const override {
        return false;
    }
    [[nodiscard]] bool supports_texture_mipmaps(rhi::TextureFormat) const override {
        return false;
    }
    [[nodiscard]] bool supports_storage_buffers() const override {
        return false;
    }

private:
    Gate& gate_;
    std::unique_ptr<rhi::Device> inner_ = tessera::rendering::null::create_null_device({});
    std::thread::id ui_thread_ = std::this_thread::get_id();
};

// Device recovery with a driver stuck in a pipeline build: the old generation is parked, not
// joined, and goes away once the build returned. The gate opens only after retire() and poll()
// came back, so a wait in either would end at the drain deadline and free the device in use.
void a_replaced_device_is_freed_without_waiting_for_its_worker() {
    using tessera::app::detail::RetiredDevices;
    BlockingDevice::Gate gate;
    CompletionQueue completions;
    RetiredDevices retired;
    std::unique_ptr<rhi::Device> device = std::make_unique<BlockingDevice>(gate);
    auto service = create_service(fresh_root("retire"), *device, completions);
    expect(service != nullptr, "the service was created");
    if (service == nullptr) {
        return;
    }
    service->configure_presentation(*device, rhi::TextureFormat::R8G8B8A8Unorm);
    gate.left = false; // the glass set was built on this thread
    service->on_frame_presented();
    for (int round = 0; round < 10000 && !gate.entered; ++round) {
        (void)completions.run(64);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    expect(gate.entered, "the worker is inside create_pipeline");

    service->shutdown(device.get());
    service->reset_presentation();
    retired.retire(std::move(device), std::move(service));
    retired.poll(completions);
    expect(retired.pending() && !gate.destroyed, "the busy generation is parked");

    gate.open = true;
    for (int round = 0; round < 10000 && retired.pending(); ++round) {
        (void)completions.run(64);
        retired.poll(completions);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    expect(!retired.pending() && gate.destroyed, "it is freed once the worker is done");
    expect(!gate.destroyed_in_use, "never under the worker");

    BlockingDevice::Gate idle_gate;
    retired.retire(std::make_unique<BlockingDevice>(idle_gate), nullptr);
    expect(!idle_gate.destroyed, "retire() itself frees nothing");
    retired.poll(completions);
    expect(idle_gate.destroyed && !retired.pending(), "a generation without a worker goes at once");
}

} // namespace

int main() {
    a_replaced_device_is_freed_without_waiting_for_its_worker();
    a_launch_never_deletes_the_apps_own_files();
    prewarm_never_builds_while_the_blob_read_is_pending();
    prewarm_starts_when_the_read_finishes_without_another_present();
    if (failures != 0) {
        tessera::testing::err() << "pipeline_cache_service: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "pipeline_cache_service: ok\n";
    return 0;
}

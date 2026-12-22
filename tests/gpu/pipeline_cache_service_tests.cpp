// SPDX-License-Identifier: MIT
//
// The window driver's pipeline cache wiring (ADR-145, issue #1860) over the null device and a
// scratch cache directory. The state machines underneath are unit-tested on a manual executor
// (`appfw_pipeline_cache_host`, `appfw_pipeline_prewarm`); this covers what only the composition
// decides. `drain()` joins the real worker, so no negative check depends on timing.

#include "pipeline_cache_service.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/testing/err_stream.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <thread>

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
    expect(service->view_transition() == nullptr && service->pipelines_pending() == 1,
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
    // Bounded pump of the real worker (at most ten seconds); it normally ends in a few rounds.
    for (int round = 0; round < 10000 && service->view_transition() == nullptr; ++round) {
        (void)completions.run(64);
        service->collect_ready();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    expect(service->view_transition() != nullptr, "the pre-warmed pipeline was installed");
    expect(service->counters().load_miss == 1, "the read finished first (an empty cache)");
}

} // namespace

int main() {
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

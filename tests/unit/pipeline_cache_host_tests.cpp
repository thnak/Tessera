// SPDX-License-Identifier: MIT
//
// App-side pipeline cache lifecycle (ADR-145, issue #1860): starting the read never delays a frame
// (it is queued, not inline), miss/corrupt/version-mismatch/device-rejected blobs fall back cold, a
// blob written at teardown loads into the next launch, and teardown drains through the executor
// without `Device::wait_idle()`. Determinism: `ManualIoExecutor`, `FakeFileSystem`, the null RHI
// device; no thread, sleep, wall clock or real file.

#include "tessera/appfw/filesystem_fake.hpp"
#include "tessera/appfw/pipeline_cache_host.hpp"
#include "tessera/appfw/pipeline_cache_store.hpp"
#include "tessera/appfw/storage_cache.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>

namespace {

int failures = 0;

bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "pipeline_cache_host: " << message << "\n";
        ++failures;
    }
    return condition;
}

using tessera::appfw::CacheConfig;
using tessera::appfw::CacheStore;
using tessera::appfw::FailStep;
using tessera::appfw::FakeFileSystem;
using tessera::appfw::pipeline_cache_key;
using tessera::appfw::pipeline_cache_kind_config;
using tessera::appfw::PipelineCacheContext;
using tessera::appfw::PipelineCacheHost;
using tessera::appfw::PipelineCacheLoadOutcome;
using tessera::rendering::null::null_device_control;
namespace rhi = tessera::rendering::rhi;

const PipelineCacheContext kContext{"host-test", "1.0.0", "0.0.1"};

CacheConfig cache_config() {
    CacheConfig config;
    config.root = "/cache";
    config.max_bytes = 8U * 1024U * 1024U;
    config.max_entries = 32;
    config.max_entry_bytes = 4U * 1024U * 1024U;
    config.kinds.push_back(pipeline_cache_kind_config());
    return config;
}

// Pump the manual executor until both queues drain (the store posts follow-up work, e.g. removing a
// rejected entry), bounded so a regression fails loudly instead of hanging.
void drain(tessera::runtime::ManualIoExecutor& executor) {
    for (int round = 0; round < 32; ++round) {
        if (executor.pending_work() > 0) {
            (void)executor.run(64);
        }
        if (executor.pending_completions() > 0) {
            (void)executor.run_completions(64);
        }
        if (executor.pending_work() == 0 && executor.pending_completions() == 0) {
            return;
        }
    }
}

std::unique_ptr<rhi::Device> make_device() {
    auto device = tessera::rendering::null::create_null_device({});
    (void)device->create_pipeline(rhi::PipelineDesc{});
    return device;
}

// One launch: its own store over the shared fake disk (a restart rebuilds the index through the
// host's `start_load` scan).
struct Launch {
    tessera::runtime::ManualIoExecutor executor;
    CacheStore store;
    std::unique_ptr<rhi::Device> device;
    std::unique_ptr<PipelineCacheHost> host;

    Launch(FakeFileSystem& disk, bool create_pipeline)
        : executor(),
          store(cache_config(), executor, disk),
          device(create_pipeline ? make_device()
                                 : tessera::rendering::null::create_null_device({})),
          host(std::make_unique<PipelineCacheHost>(store, *device, kContext)) {}
};

} // namespace

int main() {
    {
        // Fault injection (the #1859 fake): the read never completes while the app is live. It is
        // queued on the background lane, the device is untouched, and the host has no blocking
        // call for a frame to reach - so the first frame runs cold without waiting. Cancelling
        // makes the fake return at once, proving the same token the store's HAL read observes.
        FakeFileSystem files;
        files.set_block_until_cancelled(FailStep::Read);
        Launch launch(files, true);
        expect(launch.host->start_load(), "the never-completing read is scheduled");
        expect(launch.executor.pending_work() > 0, "the read sits on the background lane");
        expect(!launch.host->load_finished() && launch.host->load_pending(),
               "the read never completes while a frame runs");
        expect(null_device_control(*launch.device)->pipeline_cache_loads() == 0,
               "the device is untouched while the read is stuck");
        expect(null_device_control(*launch.device)->wait_idle_calls() == 0,
               "nothing waited on the device");
        launch.host->cancel_load();
        drain(launch.executor);
        expect(launch.host->counters().load_failed == 1,
               "the cancelled stuck read reports failure, never a false hit");
    }

    {
        // A slow read: scheduling returns at once, nothing reaches the device inline, and a frame
        // can run while the read is still queued. This is the "never delays the first frame" rule.
        FakeFileSystem files;
        Launch launch(files, true);
        expect(launch.host->start_load(), "the cold read is scheduled");
        expect(launch.host->load_pending(), "the read is pending");
        expect(launch.host->pending() == 1, "one operation is outstanding");
        expect(launch.executor.pending_work() > 0, "the read is queued on the background lane");
        expect(launch.host->counters().load_scheduled == 1, "the schedule is counted");
        expect(null_device_control(*launch.device)->pipeline_cache_loads() == 0,
               "the device is untouched before the completion");
        expect(launch.host->counters().load_hit == 0 && launch.host->counters().load_miss == 0,
               "no outcome is reported before the read runs");
        // Frames do not call into the host beyond observing it; the host has no wait API at all.
        expect(!launch.host->load_finished(), "the read has not finished");
        expect(null_device_control(*launch.device)->wait_idle_calls() == 0,
               "no device-wide wait was requested");

        drain(launch.executor);
        expect(!launch.host->load_pending() && launch.host->load_finished(), "the read completed");
        expect(launch.host->counters().load_miss == 1,
               "a missing blob is a counted miss, not a failure");
        expect(null_device_control(*launch.device)->pipeline_cache_loads() == 0,
               "the miss never reached the device");
    }

    {
        // A corrupt entry is dropped by the store before the device sees it.
        FakeFileSystem files;
        const auto identity = tessera::rendering::null::create_null_device({})->device_identity();
        const std::string path = "/cache/pipelines/" + pipeline_cache_key(identity, kContext);
        files.put(path, "this is not a cache envelope");
        Launch launch(files, false);
        expect(launch.host->start_load(), "a read over a corrupt entry is scheduled");
        drain(launch.executor);
        expect(launch.host->counters().load_corrupt == 1,
               "the corrupt entry is counted and dropped");
        expect(!files.has_file(path), "the corrupt entry is deleted");
        expect(null_device_control(*launch.device)->pipeline_cache_loads() == 0,
               "the corrupt blob never reached the device");
    }

    {
        // Write at teardown, then a second launch loads it into a fresh device over the same disk.
        FakeFileSystem files;
        Launch first(files, true);
        (void)first.host->start_load();
        drain(first.executor);
        expect(first.host->write_back(), "teardown schedules the blob write");
        expect(first.host->pending() == 1, "the write is outstanding");
        drain(first.executor);
        expect(first.host->counters().write_stored == 1, "the blob was stored");
        const std::string path =
            "/cache/pipelines/" + pipeline_cache_key(first.device->device_identity(), kContext);
        expect(files.has_file(path), "the blob is under the pipelines kind and device key");
        expect(first.host->counters().load_miss == 1, "the first launch ran cold (an empty store)");
        expect(null_device_control(*first.device)->wait_idle_calls() == 0,
               "the write path never calls wait_idle()");

        Launch second(files, true);
        expect(second.host->start_load(), "the second launch schedules its read");
        drain(second.executor);
        expect(second.host->counters().load_hit == 1, "the second device loaded the blob");
        expect(null_device_control(*second.device)->pipeline_cache_loads() == 1,
               "exactly one blob reached the device");
        expect(second.device->pipeline_cache_data() == first.device->pipeline_cache_data(),
               "the round-tripped blob serializes identically");
    }

    {
        // A warm launch whose blob did not change writes nothing at teardown, so there is nothing
        // to drain.
        FakeFileSystem files;
        Launch first(files, true);
        (void)first.host->write_back();
        drain(first.executor);

        Launch warm(files, false);
        (void)warm.host->start_load();
        drain(warm.executor);
        warm.host->shutdown();
        expect(warm.executor.pending_work() == 0 && warm.host->pending() == 0,
               "an unchanged blob posts no write");
        expect(warm.host->counters().write_unchanged == 1 &&
                   warm.host->counters().write_scheduled == 0 &&
                   warm.host->counters().write_refused == 0,
               "the skipped write is counted as unchanged");

        // Any other size or hash is written: the skip never keeps a stale entry.
        std::size_t stored = 0;
        const auto result = tessera::appfw::pipeline_cache_store_if_changed(
            warm.store, *warm.device, kContext, tessera::appfw::PipelineCacheFingerprint{1, 2}, {},
            [&](bool ok) { stored += ok ? 1U : 0U; });
        expect(result == tessera::appfw::PipelineCacheStoreResult::Scheduled,
               "a changed blob is scheduled");
        drain(warm.executor);
        expect(stored == 1, "a changed blob is written");
    }

    {
        // A different app version is a different key: the read misses and the cold path runs.
        FakeFileSystem files;
        Launch first(files, true);
        (void)first.host->start_load();
        drain(first.executor);
        expect(first.host->write_back(), "the first version stores a blob");
        drain(first.executor);

        PipelineCacheContext newer = kContext;
        newer.app_version = "2.0.0";
        tessera::runtime::ManualIoExecutor executor;
        CacheStore store(cache_config(), executor, files);
        auto device = make_device();
        PipelineCacheHost host(store, *device, newer);
        expect(host.start_load(), "a version-mismatched read is scheduled");
        drain(executor);
        expect(host.counters().load_miss == 1, "the app-version mismatch misses");
        expect(null_device_control(*device)->pipeline_cache_loads() == 0,
               "no blob reached the device on the mismatch");
    }

    {
        // A store-valid blob the device rejects (a stale driver payload) is removed; the next
        // launch is cold.
        FakeFileSystem files;
        Launch launch(files, true);
        (void)launch.host->start_load();
        drain(launch.executor);
        (void)launch.host->write_back();
        drain(launch.executor);
        const std::string key = pipeline_cache_key(launch.device->device_identity(), kContext);
        const std::string path = "/cache/pipelines/" + key;
        std::expected<void, tessera::appfw::StorageError> put =
            std::unexpected(tessera::appfw::StorageError{});
        expect(launch.store.put(std::string(tessera::appfw::kPipelineCacheKind), key,
                                "not-a-pipeline-blob", {}, [&](auto result) { put = result; }),
               "a device-rejected payload is stored");
        drain(launch.executor);
        expect(put.has_value(), "the replacement entry was written");

        Launch next(files, false);
        expect(next.host->start_load(), "loading the device-rejected entry is scheduled");
        drain(next.executor);
        expect(next.host->counters().load_rejected == 1, "the device rejection is counted");
        expect(!files.has_file(path), "the rejected entry was removed");
        expect(null_device_control(*next.device)->pipeline_cache_loads() == 0,
               "the rejected payload was never accepted");
    }

    {
        // Teardown with a read still in flight: shutdown cancels it and schedules the final write;
        // the executor's bounded drain finishes the write, and no device-wide wait happens. The
        // fake blocks the read until the cancellation callback fires, so this is the #1859
        // in-flight case rather than an empty queue.
        FakeFileSystem files;
        files.set_block_until_cancelled(FailStep::Read);
        Launch launch(files, true);
        expect(launch.host->start_load(), "the read is queued");
        expect(launch.host->load_pending(), "the read is in flight at teardown");
        launch.host->shutdown();
        expect(launch.host->pending() == 1, "shutdown leaves only the final write outstanding");
        expect(launch.host->counters().write_scheduled == 1, "the final write is scheduled");
        drain(launch.executor);
        expect(launch.host->counters().write_stored == 1, "the drain stored the final blob");
        expect(launch.host->counters().load_failed == 1,
               "the cancelled read reports failure, never a false hit");
        expect(null_device_control(*launch.device)->wait_idle_calls() == 0,
               "teardown never calls wait_idle()");
        launch.host->shutdown();
        expect(launch.host->counters().write_scheduled == 1, "shutdown is idempotent");
    }

    {
        // Cancel-only teardown (a driver build is still in flight): the read is dropped and no
        // write is scheduled, so nothing serializes against the worker.
        FakeFileSystem files;
        Launch launch(files, true);
        expect(launch.host->start_load(), "the read is queued");
        launch.host->cancel_load();
        expect(launch.host->pending() == 0, "cancel_load leaves nothing outstanding");
        expect(launch.host->counters().write_scheduled == 0,
               "cancel_load does not schedule a write");
        drain(launch.executor);
        expect(launch.host->counters().load_failed == 1,
               "the cancelled read reports failure, never a false hit");
    }

    {
        // The seam that keeps a worker's pipeline build off the cache object a load replaces: the
        // callback waits for a pending read and sees the blob already applied.
        FakeFileSystem files;
        Launch first(files, true);
        (void)first.host->write_back();
        drain(first.executor);

        Launch launch(files, false);
        std::size_t calls = 0;
        std::size_t loads_at_call = 0;
        const auto on_finished = [&] {
            ++calls;
            loads_at_call = null_device_control(*launch.device)->pipeline_cache_loads();
        };
        launch.host->when_load_finished(on_finished);
        expect(calls == 1, "with no read pending the callback runs at once");
        expect(launch.host->start_load(), "the read is queued");
        launch.host->when_load_finished(on_finished);
        (void)launch.executor.run(64);
        expect(calls == 1, "the callback waits while the completion is undelivered");
        drain(launch.executor);
        expect(calls == 2 && loads_at_call == 1, "it runs once, after the blob was applied");

        Launch cancelled(files, false);
        expect(cancelled.host->start_load(), "the read is queued");
        cancelled.host->when_load_finished([&] { ++calls; });
        cancelled.host->cancel_load();
        drain(cancelled.executor);
        expect(calls == 2, "a cancelled read drops the callback");
    }

    {
        // A device with no serialized cache data schedules nothing (the null device stays empty
        // until a pipeline exists), so a failed write is counted and the UI thread never waits.
        FakeFileSystem files;
        Launch launch(files, false);
        expect(!launch.host->write_back(), "an empty blob is not scheduled");
        expect(launch.host->counters().write_scheduled == 0 &&
                   launch.host->counters().write_refused == 1,
               "the empty blob is counted as a refused write");
        expect(launch.host->pending() == 0, "nothing is left outstanding");
    }

    if (failures != 0) {
        tessera::testing::err() << "pipeline_cache_host: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "pipeline_cache_host: ok\n";
    return 0;
}

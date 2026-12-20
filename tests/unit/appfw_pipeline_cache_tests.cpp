// SPDX-License-Identifier: MIT
//
// Pipeline cache persistence behind `CacheStore` (ADR-144, issue #1860): key derivation includes
// device/driver identity plus app and framework versions; a stored blob loads on the next launch;
// corrupt, mismatched and device-rejected blobs are dropped; nothing waits on the UI thread.

#include "tessera/appfw/filesystem_fake.hpp"
#include "tessera/appfw/pipeline_cache_store.hpp"
#include "tessera/appfw/storage_cache.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

int failures = 0;

bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "appfw_pipeline_cache: " << message << "\n";
        ++failures;
    }
    return condition;
}

} // namespace

int main() {
    using namespace tessera::appfw;
    using namespace tessera::rendering;
    using tessera::runtime::ManualIoExecutor;

    auto identity = rhi::DeviceIdentity{};
    identity.backend = rhi::Backend::Vulkan;
    identity.rhi_version = rhi::kRhiVersion;
    for (std::size_t index = 0; index < identity.device_uuid.size(); ++index) {
        identity.device_uuid[index] = static_cast<std::uint8_t>(index + 1U);
        identity.driver_uuid[index] = static_cast<std::uint8_t>(0x80U + index);
    }
    identity.driver_id = 7;
    identity.driver_version = 123456;
    identity.vendor_id = 0x10DE;
    identity.device_id = 0x2684;

    const PipelineCacheContext context{"demo-app", "1.2.3", "0.0.1"};
    const std::string base_key = pipeline_cache_key(identity, context);
    expect(!base_key.empty() && base_key.size() <= 128U && is_valid_entry_name(base_key),
           "the key is a valid cache entry name");
    expect(pipeline_cache_key(identity, context) == base_key, "the key is deterministic");

    const auto changed_key = [&](auto mutate) {
        rhi::DeviceIdentity copy = identity;
        PipelineCacheContext copy_context = context;
        mutate(copy, copy_context);
        return pipeline_cache_key(copy, copy_context) != base_key;
    };
    expect(changed_key([](rhi::DeviceIdentity& i, auto&) { i.backend = rhi::Backend::D3D12; }),
           "backend is part of the key");
    expect(changed_key([](rhi::DeviceIdentity& i, auto&) { i.rhi_version += 1; }),
           "RHI version is part of the key");
    expect(changed_key([](rhi::DeviceIdentity& i, auto&) { i.device_uuid[3] ^= 1U; }),
           "device UUID is part of the key");
    expect(changed_key([](rhi::DeviceIdentity& i, auto&) { i.driver_uuid[15] ^= 1U; }),
           "driver UUID is part of the key");
    expect(changed_key([](rhi::DeviceIdentity& i, auto&) { i.driver_id += 1; }),
           "driver id is part of the key");
    expect(changed_key([](rhi::DeviceIdentity& i, auto&) { i.driver_version += 1; }),
           "driver version is part of the key");
    expect(changed_key([](rhi::DeviceIdentity& i, auto&) { i.vendor_id += 1; }),
           "vendor id is part of the key");
    expect(changed_key([](rhi::DeviceIdentity& i, auto&) { i.device_id += 1; }),
           "device id is part of the key");
    expect(changed_key([](auto&, PipelineCacheContext& c) { c.app_id += "x"; }),
           "app id is part of the key");
    expect(changed_key([](auto&, PipelineCacheContext& c) { c.app_version = "1.2.4"; }),
           "app version is part of the key");
    expect(changed_key([](auto&, PipelineCacheContext& c) { c.framework_version = "0.0.2"; }),
           "framework version is part of the key");

    CacheConfig config;
    config.root = "/cache";
    config.max_bytes = 4U * 1024U * 1024U;
    config.max_entries = 16;
    config.max_entry_bytes = 1024U * 1024U;
    config.kinds.push_back(pipeline_cache_kind_config());

    ManualIoExecutor executor;
    FakeFileSystem files;
    CacheStore store(config, executor, files);
    const auto run = [&] {
        for (int round = 0; round < 8; ++round) {
            if (executor.pending_work() > 0) {
                executor.run(64);
            }
            if (executor.pending_completions() > 0) {
                executor.run_completions(64);
            }
            if (executor.pending_work() == 0 && executor.pending_completions() == 0) {
                break;
            }
        }
    };

    auto first = null::create_null_device({});
    // A fresh device has no cache data, so nothing is scheduled or completed.
    bool completed = false;
    expect(!pipeline_cache_store(store, *first, context, {},
                                 [&](bool stored) {
                                     completed = true;
                                     expect(!stored, "an empty blob is not stored");
                                 }),
           "storing with no cache data returns false");
    expect(!completed && executor.pending_work() == 0, "nothing was posted for an empty blob");

    auto pipeline = first->create_pipeline(rhi::PipelineDesc{});
    expect(pipeline != nullptr, "first null pipeline created");
    bool stored = false;
    expect(pipeline_cache_store(store, *first, context, {}, [&](bool ok) { stored = ok; }),
           "a non-empty cache blob is scheduled");
    run();
    expect(stored, "the blob was written");
    const std::string stored_key = pipeline_cache_key(first->device_identity(), context);
    expect(stored_key != base_key, "the null device identity differs from the synthetic key");
    const std::string path = "/cache/pipelines/" + stored_key;
    expect(files.has_file(path), "the blob is stored under the pipelines kind and key");
    expect(store.stats().privacy_refused == 0 && store.kind_stats(kPipelineCacheKind).entries == 1,
           "the pipeline kind holds one entry");

    // Second launch: a fresh device with the same identity loads the blob. The read is queued, not
    // run inline, so the caller (startup) gets the device back and can render cold while it lands.
    auto second = null::create_null_device({});
    bool loaded = false;
    int completions = 0;
    expect(pipeline_cache_load(store, *second, context, {},
                               [&](bool ok) {
                                   loaded = ok;
                                   ++completions;
                               }),
           "loading is scheduled");
    expect(completions == 0 && !loaded && executor.pending_work() > 0,
           "the read does not complete inline; startup never waits on the cache");
    run();
    expect(completions == 1 && loaded, "the stored blob loaded into the second device");
    expect(null::null_device_control(*second) != nullptr &&
               null::null_device_control(*second)->pipeline_cache_loads() == 1,
           "the device accepted one cache load");
    expect(second->pipeline_cache_data() == first->pipeline_cache_data(),
           "the device serializes the round-tripped blob");

    // App version mismatch: the key misses, the cold path runs, no device load.
    auto third = null::create_null_device({});
    PipelineCacheContext newer = context;
    newer.app_version = "1.3.0";
    loaded = true;
    expect(pipeline_cache_load(store, *third, newer, {}, [&](bool ok) { loaded = ok; }),
           "a cold load is scheduled");
    run();
    expect(!loaded, "a version mismatch misses");
    expect(null::null_device_control(*third)->pipeline_cache_loads() == 0,
           "no blob reached the device on a key miss");

    // A corrupt cache entry is detected by the CacheStore and dropped before the device sees it.
    std::string content = files.content_of(path);
    content[content.size() / 2] ^= 0x3CU;
    files.put(path, content);
    auto fourth = null::create_null_device({});
    loaded = true;
    expect(pipeline_cache_load(store, *fourth, context, {}, [&](bool ok) { loaded = ok; }),
           "loading a corrupt entry is scheduled");
    run();
    expect(!loaded, "a corrupt entry does not load");
    expect(store.stats().corrupt_dropped == 1 && !files.has_file(path),
           "the corrupt entry was deleted by CacheStore");
    expect(null::null_device_control(*fourth)->pipeline_cache_loads() == 0,
           "the corrupt blob never reached the device");

    // A store-valid blob the device rejects (stale driver payload) is removed so the next launch is
    // cold.
    auto fifth = null::create_null_device({});
    (void)fifth->create_pipeline(rhi::PipelineDesc{});
    stored = false;
    expect(pipeline_cache_store(store, *fifth, context, {}, [&](bool ok) { stored = ok; }),
           "re-storing the blob is scheduled");
    run();
    expect(stored && files.has_file(path), "the replacement entry is stored");
    std::expected<void, StorageError> replaced = std::unexpected(StorageError{});
    const bool put_valid_envelope =
        store.put(std::string(kPipelineCacheKind), stored_key, "not-a-pipeline-blob", {},
                  [&](auto result) { replaced = result; });
    run();
    expect(put_valid_envelope && replaced.has_value(), "a device-rejected payload is stored");
    auto sixth = null::create_null_device({});
    loaded = true;
    expect(pipeline_cache_load(store, *sixth, context, {}, [&](bool ok) { loaded = ok; }),
           "loading a device-rejected entry is scheduled");
    run();
    expect(!loaded, "the device rejected the payload");
    expect(!files.has_file(path) && store.stats().entries == 0,
           "the device-rejected entry was removed from the store");
    expect(null::null_device_control(*sixth)->pipeline_cache_loads() == 0,
           "the rejected payload was never accepted");

    if (failures != 0) {
        tessera::testing::err() << "appfw_pipeline_cache: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "appfw_pipeline_cache: ok\n";
    return 0;
}

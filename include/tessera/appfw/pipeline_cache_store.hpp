// SPDX-License-Identifier: MIT
//
// Persisting a device's pipeline cache blob through the shared `CacheStore` (ADR-145, issue #1860).
//
// The entry name is derived from the device/driver identity (UUIDs, ids and version) plus the app
// and framework versions, so a driver update, another GPU, a new app version or a new framework
// version simply misses and the cold path runs. The blob itself carries the same device identity
// inside its envelope, so a mismatched or corrupt entry is dropped even if it reached the device.
// Reads and writes run on the store's background I/O lane; startup never waits for the cache.

#pragma once

#include "tessera/appfw/storage_cache.hpp"
#include "tessera/rendering/rhi/device.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace tessera::appfw {

// The CacheStore kind holding pipeline cache blobs. A store used with the helpers below must
// register this kind (see `pipeline_cache_kind_config`) in its `CacheConfig::kinds`.
inline constexpr std::string_view kPipelineCacheKind = "pipelines";

struct PipelineCacheContext {
    std::string app_id;
    std::string app_version;
    std::string framework_version;
};

// Default kind budget: 16 MiB total, at most four driver generations/entries, and an 8 MiB blob.
[[nodiscard]] CacheKindConfig
pipeline_cache_kind_config(std::size_t max_bytes = 16U * 1024U * 1024U, std::size_t max_entries = 4,
                           std::size_t max_entry_bytes = 8U * 1024U * 1024U);

// Deterministic cache entry name (valid entry name, <= 128 bytes) covering backend, RHI version,
// device/driver UUIDs and ids/version, and the app id, app version and framework version.
[[nodiscard]] std::string
pipeline_cache_key(const tessera::rendering::rhi::DeviceIdentity& identity,
                   const PipelineCacheContext& context);

// Why a load ended, reported once on the completion thread. `Miss` is the ordinary cold path;
// `Corrupt` and `DeviceRejected` are the disposable-cache drops ADR-145 promises; `Failed` is an
// I/O or store failure. The counters an app exposes distinguish them without inspecting errors.
enum class PipelineCacheLoadOutcome : std::uint8_t {
    Hit = 0,            // found, applied to the device (.load_pipeline_cache returned true)
    Miss = 1,           // no entry for this key (another device/driver, app or framework version)
    Corrupt = 2,        // the store detected a bad envelope/checksum and deleted the entry
    DeviceRejected = 3, // store-valid blob the device refused; removed so the next launch is cold
    Failed = 4,         // the store reported an I/O/other failure
};

// Size and FNV-1a hash of a serialized blob: enough to tell that teardown would rewrite the bytes
// already on disk, without keeping a copy of them. The empty value matches no blob.
struct PipelineCacheFingerprint {
    std::size_t size = 0;
    std::uint64_t hash = 0;

    friend bool operator==(const PipelineCacheFingerprint&,
                           const PipelineCacheFingerprint&) = default;
};

// Loads the persisted blob for `device` asynchronously and calls `device.load_pipeline_cache()`
// on the completion thread when an entry was found, reporting the outcome. `store` and `device`
// (and `loaded`, which receives the blob's fingerprint on a `Hit` before `completion` runs)
// are borrowed and must outlive the operation. Returns false (and never calls `completion`) when
// nothing was scheduled; the cold path then runs immediately.
[[nodiscard]] bool
pipeline_cache_load(CacheStore& store, tessera::rendering::rhi::Device& device,
                    const PipelineCacheContext& context, runtime::CancellationToken token,
                    std::function<void(PipelineCacheLoadOutcome outcome)> completion,
                    PipelineCacheFingerprint* loaded = nullptr);

// Boolean convenience for callers that only need "did a blob load". Delegates to the outcome form.
[[nodiscard]] bool pipeline_cache_load(CacheStore& store, tessera::rendering::rhi::Device& device,
                                       const PipelineCacheContext& context,
                                       runtime::CancellationToken token = {},
                                       std::function<void(bool loaded)> completion = {});

// Serializes `device`'s pipeline cache on the calling thread (call outside the frame hot path) and
// stores it asynchronously. Returns false (and never calls `completion`) when the device has no
// cache data or the store refused the put; otherwise `completion` receives whether the write
// succeeded.
[[nodiscard]] bool pipeline_cache_store(CacheStore& store,
                                        const tessera::rendering::rhi::Device& device,
                                        const PipelineCacheContext& context,
                                        runtime::CancellationToken token = {},
                                        std::function<void(bool stored)> completion = {});

enum class PipelineCacheStoreResult : std::uint8_t {
    Scheduled = 0, // the write was posted; `completion` runs once
    Unchanged = 1, // the blob equals `on_disk`: nothing to write
    Refused = 2,   // no cache data, or the store refused the put
};

// `pipeline_cache_store` that posts nothing when the serialized blob matches `on_disk`, so a
// warm launch leaves the entry alone and teardown has no write to drain. `completion` runs only
// for `Scheduled`.
[[nodiscard]] PipelineCacheStoreResult pipeline_cache_store_if_changed(
    CacheStore& store, const tessera::rendering::rhi::Device& device,
    const PipelineCacheContext& context, const PipelineCacheFingerprint& on_disk,
    runtime::CancellationToken token = {}, std::function<void(bool stored)> completion = {});

} // namespace tessera::appfw

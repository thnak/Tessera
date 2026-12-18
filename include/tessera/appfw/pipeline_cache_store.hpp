// SPDX-License-Identifier: MIT
//
// Persisting a device's pipeline cache blob through the shared `CacheStore` (ADR-144, issue #1860).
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

// Loads the persisted blob for `device` asynchronously and calls `device.load_pipeline_cache()`
// on the completion thread when an entry was found. A miss or corrupt entry is `loaded == false`;
// a blob the device rejects is removed from the store. `store` and `device` are borrowed and must
// outlive the operation. Returns false (and never calls `completion`) when nothing was scheduled.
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

} // namespace tessera::appfw

// SPDX-License-Identifier: MIT

#include "tessera/appfw/pipeline_cache_store.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace tessera::appfw {
namespace {

constexpr std::uint64_t kFnvOffset = 1469598103934665603ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

void hash_bytes(std::uint64_t& hash, const void* data, std::size_t size) {
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    for (std::size_t index = 0; index < size; ++index) {
        hash = (hash ^ bytes[index]) * kFnvPrime;
    }
}

void hash_u32(std::uint64_t& hash, std::uint32_t value) {
    const std::uint8_t bytes[4] = {static_cast<std::uint8_t>(value & 0xFFU),
                                   static_cast<std::uint8_t>((value >> 8U) & 0xFFU),
                                   static_cast<std::uint8_t>((value >> 16U) & 0xFFU),
                                   static_cast<std::uint8_t>((value >> 24U) & 0xFFU)};
    hash_bytes(hash, bytes, sizeof(bytes));
}

void hash_string(std::uint64_t& hash, std::string_view text) {
    hash_u32(hash, static_cast<std::uint32_t>(text.size()));
    hash_bytes(hash, text.data(), text.size());
}

[[nodiscard]] std::string hex64(std::uint64_t value) {
    constexpr char kHex[] = "0123456789abcdef";
    std::string text(16, '0');
    for (int index = 15; index >= 0; --index) {
        text[static_cast<std::size_t>(index)] = kHex[value & 0xFU];
        value >>= 4U;
    }
    return text;
}

[[nodiscard]] PipelineCacheFingerprint fingerprint_of(const void* data, std::size_t size) {
    std::uint64_t hash = kFnvOffset;
    hash_bytes(hash, data, size);
    return PipelineCacheFingerprint{size, hash};
}

} // namespace

CacheKindConfig pipeline_cache_kind_config(std::size_t max_bytes, std::size_t max_entries,
                                           std::size_t max_entry_bytes) {
    return CacheKindConfig{std::string(kPipelineCacheKind), max_bytes, max_entries,
                           max_entry_bytes};
}

std::string pipeline_cache_key(const tessera::rendering::rhi::DeviceIdentity& identity,
                               const PipelineCacheContext& context) {
    std::uint64_t hash = kFnvOffset;
    hash_u32(hash, static_cast<std::uint32_t>(identity.backend));
    hash_u32(hash, identity.rhi_version);
    hash_bytes(hash, identity.device_uuid.data(), identity.device_uuid.size());
    hash_bytes(hash, identity.driver_uuid.data(), identity.driver_uuid.size());
    hash_u32(hash, identity.driver_id);
    hash_u32(hash, identity.driver_version);
    hash_u32(hash, identity.vendor_id);
    hash_u32(hash, identity.device_id);
    hash_string(hash, context.app_id);
    hash_string(hash, context.app_version);
    hash_string(hash, context.framework_version);
    return "pipeline-" + hex64(hash);
}

bool pipeline_cache_load(CacheStore& store, tessera::rendering::rhi::Device& device,
                         const PipelineCacheContext& context, runtime::CancellationToken token,
                         std::function<void(PipelineCacheLoadOutcome outcome)> completion,
                         PipelineCacheFingerprint* loaded) {
    const std::string name = pipeline_cache_key(device.device_identity(), context);
    return store.get(std::string(kPipelineCacheKind), name, token,
                     [&device, &store, name, loaded, completion = std::move(completion)](
                         std::expected<StoredValue, StorageError> result) mutable {
                         PipelineCacheLoadOutcome outcome = PipelineCacheLoadOutcome::Failed;
                         if (result.has_value()) {
                             const auto bytes = std::span<const std::uint8_t>(
                                 reinterpret_cast<const std::uint8_t*>(result->data.data()),
                                 result->data.size());
                             if (device.load_pipeline_cache(bytes)) {
                                 outcome = PipelineCacheLoadOutcome::Hit;
                                 if (loaded != nullptr) {
                                     *loaded = fingerprint_of(bytes.data(), bytes.size());
                                 }
                             } else {
                                 outcome = PipelineCacheLoadOutcome::DeviceRejected;
                                 // The store checksum matched but the device rejected the driver
                                 // payload; a cache entry is disposable, so drop it so the next
                                 // launch starts cold.
                                 (void)store.remove(std::string(kPipelineCacheKind), name, {}, {});
                             }
                         } else if (result.error().code == StorageErrorCode::NotFound) {
                             outcome = PipelineCacheLoadOutcome::Miss;
                         } else if (result.error().code == StorageErrorCode::Corrupted) {
                             outcome = PipelineCacheLoadOutcome::Corrupt;
                         }
                         if (completion) {
                             completion(outcome);
                         }
                     });
}

bool pipeline_cache_load(CacheStore& store, tessera::rendering::rhi::Device& device,
                         const PipelineCacheContext& context, runtime::CancellationToken token,
                         std::function<void(bool loaded)> completion) {
    if (!completion) {
        return pipeline_cache_load(store, device, context, std::move(token),
                                   std::function<void(PipelineCacheLoadOutcome)>{});
    }
    return pipeline_cache_load(
        store, device, context, std::move(token),
        [completion = std::move(completion)](PipelineCacheLoadOutcome outcome) mutable {
            completion(outcome == PipelineCacheLoadOutcome::Hit);
        });
}

bool pipeline_cache_store(CacheStore& store, const tessera::rendering::rhi::Device& device,
                          const PipelineCacheContext& context, runtime::CancellationToken token,
                          std::function<void(bool stored)> completion) {
    return pipeline_cache_store_if_changed(store, device, context, {}, std::move(token),
                                           std::move(completion)) ==
           PipelineCacheStoreResult::Scheduled;
}

PipelineCacheStoreResult pipeline_cache_store_if_changed(
    CacheStore& store, const tessera::rendering::rhi::Device& device,
    const PipelineCacheContext& context, const PipelineCacheFingerprint& on_disk,
    runtime::CancellationToken token, std::function<void(bool stored)> completion) {
    const std::vector<std::uint8_t> blob = device.pipeline_cache_data();
    if (blob.empty()) {
        return PipelineCacheStoreResult::Refused;
    }
    if (fingerprint_of(blob.data(), blob.size()) == on_disk) {
        return PipelineCacheStoreResult::Unchanged;
    }
    const std::string name = pipeline_cache_key(device.device_identity(), context);
    std::string payload(blob.begin(), blob.end());
    const bool scheduled = store.put(
        std::string(kPipelineCacheKind), name, std::move(payload), token,
        [completion = std::move(completion)](std::expected<void, StorageError> result) mutable {
            if (completion) {
                completion(result.has_value());
            }
        });
    return scheduled ? PipelineCacheStoreResult::Scheduled : PipelineCacheStoreResult::Refused;
}

} // namespace tessera::appfw
